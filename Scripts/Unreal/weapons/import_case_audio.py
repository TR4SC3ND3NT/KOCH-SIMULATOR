# Imports the first-person guitar-case sequence foley (Scripts/Unreal/weapons/make_gun_audio.py "case") as A_Case_* sound
# waves and SC_Case_* cues (gun-handling attenuation) into /Game/KochSimulator/Weapons/Audio; UKochGuitarCaseComponent
# loads the cues by path. R3 weapons. Re-run after regenerating the waves (it replaces them).
# Run headless: UnrealEditor-Cmd <uproject> -run=pythonscript -script="<repo>/Scripts/Unreal/weapons/import_case_audio.py"
#   [-- <wav dir>]   (default C:/Dev/KOCH-ASSETS/weapons/audio)
import sys

import unreal

AUDIO = "/Game/KochSimulator/Weapons/Audio"
NAMES = ("Case_Open", "Case_RifleOut", "Case_RifleIn", "Case_Close")


def source_dir():
    args = sys.argv[1:]
    return args[args.index("--") + 1] if "--" in args and args.index("--") + 1 < len(args) else "C:/Dev/KOCH-ASSETS/weapons/audio"


def import_waves(src):
    tasks = []
    for name in NAMES:
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", f"{src}/{name}.wav")
        task.set_editor_property("destination_path", AUDIO)
        task.set_editor_property("destination_name", f"A_{name}")
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", True)
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)


def make_cue(name, attenuation):
    """SC_<name>: one wave player on A_<name>, gun-handling attenuation."""
    path = f"{AUDIO}/SC_{name}"
    wave = unreal.load_asset(f"{AUDIO}/A_{name}")
    if wave is None:
        raise RuntimeError(f"A_{name} was not imported")
    if not unreal.EditorAssetLibrary.does_asset_exist(path):
        try:
            factory = unreal.SoundCueFactoryNew()
            factory.set_editor_property("initial_sound_waves", [wave])
            unreal.AssetToolsHelpers.get_asset_tools().create_asset(f"SC_{name}", AUDIO, unreal.SoundCue, factory)
        except Exception:
            # the factory field is not settable from Python in this engine: VibeUE's cue service, as setup_player_weapons.py
            if not unreal.SoundCueService.create_sound_cue(path, "").success:
                raise RuntimeError(f"could not create {path}")
            unreal.SoundCueService.add_wave_player_node(path, wave.get_path_name(), -300, 0)
            player = next(i for i, n in enumerate(unreal.SoundCueService.list_nodes(path)) if "WavePlayer" in n.node_class)
            unreal.SoundCueService.set_root_node(path, player)
            unreal.SoundCueService.save_sound_cue(path)
    cue = unreal.load_asset(path)
    cue.set_editor_property("attenuation_settings", attenuation)
    cue.set_editor_property("volume_multiplier", 0.9)
    if not unreal.EditorAssetLibrary.save_loaded_asset(cue, False):
        raise RuntimeError(f"could not save {path}")
    unreal.log(f"import_case_audio: {path} ({wave.get_editor_property('duration'):.2f} s)")


def main():
    import_waves(source_dir())
    attenuation = unreal.load_asset(f"{AUDIO}/ATT_GunHandling")
    for name in NAMES:
        make_cue(name, attenuation)
    unreal.log("import_case_audio: done")


main()
