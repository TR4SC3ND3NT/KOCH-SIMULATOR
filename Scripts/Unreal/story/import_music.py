# UE 5.8 editor script (R4 audio): imports the score made by make_music.py (Saved/KochGenerated/Music/*.wav) into
# /Game/KochSimulator/Audio/Music (cooked folder). Stems (S_Music_*) are set to loop and to the Music sound class so the
# Music slider drives them; stingers (S_Sting_*) play once. UKochMusicSubsystem loads them by these paths.
# Run make_music.py first, then (Output Log, Cmd = Python):  py "<repo>/Scripts/Unreal/story/import_music.py"
import glob
import os

import unreal

DEST = "/Game/KochSimulator/Audio/Music"
MUSIC_CLASS = "/Game/KochSimulator/Audio/SC_Music"


def log(msg):
    unreal.log("import_music: " + msg)


def main():
    saved = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    files = sorted(glob.glob(os.path.join(saved, "KochGenerated", "Music", "*.wav")))
    if not files:
        raise RuntimeError("import_music: no WAVs in Saved/KochGenerated/Music (run make_music.py first)")
    tasks = []
    for path in files:
        task = unreal.AssetImportTask()
        name = os.path.splitext(os.path.basename(path))[0]
        for k, v in (("filename", path), ("destination_path", DEST), ("destination_name", name),
                     ("replace_existing", True), ("automated", True), ("save", False)):
            task.set_editor_property(k, v)
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

    music_class = unreal.load_asset(MUSIC_CLASS)
    for path in files:
        name = os.path.splitext(os.path.basename(path))[0]
        wave = unreal.load_asset("%s/%s" % (DEST, name))
        if wave is None:
            unreal.log_warning("import_music: %s did not import" % name)
            continue
        is_stem = name.startswith("S_Music_")
        wave.set_editor_property("looping", is_stem)
        if music_class:
            wave.set_editor_property("sound_class_object", music_class)
        unreal.EditorAssetLibrary.save_loaded_asset(wave, False)
        log("%s (%s)" % (name, "loop" if is_stem else "one shot"))


main()
