# UE 5.8 editor script (R4 story): builds the opening scene /Game/KochSimulator/Narrative/LS_Opening, a 14 s Level
# Sequence of three spawnable cine cameras on the prologue street (wide establishing shot of the KOCH HQ, the gate from
# street level, then a push-in that ends at the player's eyes at PlayerStart_Prologue). AShooterPlayerController plays it
# before the prologue (any key skips) with the UKochOpeningWidget overlay (place caption, phone message, TODO_LORE).
# Canon: he rides the bus, gets off and crosses the road to the gate (docs/lore/canon/00_canon_summary.md); there is no
# bus asset yet, so the scene shows the arrival and the message instead of the ride.
# Rebuilds the asset on every run (deletes the old one). Opens L_GreyboxTest; save the open level first.
# Tweak framing in Sequencer afterwards if a shot clips (camera keys are plain transform keys).
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/make_opening_sequence.py"
import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
FOLDER = "/Game/KochSimulator/Narrative"
NAME = "LS_Opening"
FPS = 30
EYE_HEIGHT = 62.0                                   # cm above the PlayerStart (capsule centre) to the camera
FALLBACK_START = ((15500.0, 13000.0, 789.0), -90.0)  # PlayerStart_Prologue if it is not loaded in the editor
GATE = (15600.0, 10500.0, 950.0)


def v(p):
    return unreal.Vector(*p)


def look(src, dst):
    return unreal.MathLibrary.find_look_at_rotation(v(src), v(dst))


def player_start():
    for actor in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
        if isinstance(actor, unreal.PlayerStart) and str(actor.get_editor_property("player_start_tag")) == "Prologue":
            loc = actor.get_actor_location()
            return (loc.x, loc.y, loc.z), actor.get_actor_rotation().yaw
    unreal.log_warning("make_opening_sequence: PlayerStart 'Prologue' not loaded, using the known street start")
    return FALLBACK_START


def channels_by_name(section):
    chans = section.get_all_channels()
    named = {}
    for ch in chans:
        named[str(ch.get_editor_property("channel_name"))] = ch
    order = ["Location.X", "Location.Y", "Location.Z", "Rotation.X", "Rotation.Y", "Rotation.Z"]
    return [named.get(n, chans[i]) for i, n in enumerate(order)]


def add_shot(seq, sub, cut_track, first, last, keys, focal):
    """keys: [(frame, (x, y, z), Rotator)]"""
    binding = sub.add_spawnable_from_class(seq, unreal.CineCameraActor)
    template = binding.get_object_template()
    if template:
        # on a spawnable template the getter returns None in 5.8.4; the property holds the component
        cam = template.get_cine_camera_component() or template.get_editor_property("camera_component")
        cam.set_editor_property("current_focal_length", focal)
        focus = cam.get_editor_property("focus_settings")
        focus.set_editor_property("focus_method", unreal.CameraFocusMethod.DISABLE)
        cam.set_editor_property("focus_settings", focus)
    track = binding.add_track(unreal.MovieScene3DTransformTrack)
    section = track.add_section()
    section.set_range(first, last)
    lx, ly, lz, roll, pitch, yaw = channels_by_name(section)
    for frame, pos, rot in keys:
        f = unreal.FrameNumber(frame)
        for ch, value in ((lx, pos[0]), (ly, pos[1]), (lz, pos[2]), (roll, 0.0), (pitch, rot.pitch), (yaw, rot.yaw)):
            ch.add_key(f, value)   # display-rate frames, auto tangents
    cut = cut_track.add_section()
    cut.set_range(first, last)
    cut.set_camera_binding_id(seq.get_binding_id(binding))


def main():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        les.load_level(LEVEL)
    start, start_yaw = player_start()
    eye = (start[0], start[1], start[2] + EYE_HEIGHT)

    path = f"{FOLDER}/{NAME}"
    unreal.LevelSequenceEditorBlueprintLibrary.close_level_sequence()
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    seq = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.LevelSequence, unreal.LevelSequenceFactoryNew())
    seq.set_display_rate(unreal.FrameRate(FPS, 1))
    seq.set_playback_start(0)
    seq.set_playback_end(14 * FPS)
    unreal.LevelSequenceEditorBlueprintLibrary.open_level_sequence(seq)
    sub = unreal.get_editor_subsystem(unreal.LevelSequenceEditorSubsystem)
    cut_track = seq.add_track(unreal.MovieSceneCameraCutTrack)

    # 1) 0-5 s: high and wide across the road, slow drift towards the HQ
    a0, a1 = (14200.0, 15600.0, 2300.0), (14650.0, 15000.0, 2050.0)
    target = (15700.0, 10200.0, 1000.0)
    add_shot(seq, sub, cut_track, 0, 5 * FPS, [(0, a0, look(a0, target)), (5 * FPS, a1, look(a1, target))], 24.0)

    # 2) 5-10 s: street level beside the stop, the gate in the distance
    b0, b1 = (start[0] + 650.0, start[1] - 550.0, start[2] + 90.0), (start[0] + 450.0, start[1] - 750.0, start[2] + 90.0)
    add_shot(seq, sub, cut_track, 5 * FPS, 10 * FPS, [(5 * FPS, b0, look(b0, GATE)), (10 * FPS, b1, look(b1, GATE))], 50.0)

    # 3) 10-14 s: from behind and above his shoulder into his eyes, ending on the player's own view
    c0 = (start[0] + 160.0, start[1] + 300.0, eye[2] + 45.0)
    end_rot = unreal.Rotator(0.0, -3.0, start_yaw)
    ahead = (eye[0] + 2000.0 * unreal.MathLibrary.cos(unreal.MathLibrary.degrees_to_radians(start_yaw)),
             eye[1] + 2000.0 * unreal.MathLibrary.sin(unreal.MathLibrary.degrees_to_radians(start_yaw)), eye[2] - 100.0)
    add_shot(seq, sub, cut_track, 10 * FPS, 14 * FPS, [(10 * FPS, c0, look(c0, ahead)), (14 * FPS, eye, end_rot)], 28.0)

    unreal.EditorAssetLibrary.save_loaded_asset(seq, False)
    unreal.LevelSequenceEditorBlueprintLibrary.close_level_sequence()
    unreal.log(f"make_opening_sequence: {path} (start {start}, yaw {start_yaw:.0f})")


main()
