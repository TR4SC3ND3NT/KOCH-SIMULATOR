# UE 5.8 editor script (R4 story/UI): content for the game shell. Idempotent.
# Creates:
#   /Game/KochSimulator/Maps/L_MainMenu       empty level, World Settings game mode = AKochMenuGameMode (C++ menu)
#   /Game/KochSimulator/Audio/SC_Music, SC_Voice  sound classes for the Music / Dialogue volume sliders
#   /Game/KochSimulator/Narrative/Ink/INK_*   compiled Ink stories (runs import_ink.py)
# Save the open level first: this script opens L_MainMenu (and leaves it open).
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/setup_story_ui.py"
import os

import unreal

MENU_MAP = "/Game/KochSimulator/Maps/L_MainMenu"
AUDIO = "/Game/KochSimulator/Audio"


def sound_class(name):
    path = f"{AUDIO}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return
    asset = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, AUDIO, unreal.SoundClass, unreal.SoundClassFactory())
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
    unreal.log(f"setup_story_ui: created {path}")


def menu_map():
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(MENU_MAP):
        if ues.get_editor_world().get_path_name().split(".")[0] != MENU_MAP:
            les.load_level(MENU_MAP)
    elif not les.new_level(MENU_MAP, False):
        unreal.log_error(f"setup_story_ui: could not create {MENU_MAP}")
        return
    ws = ues.get_editor_world().get_world_settings()
    ws.modify()
    ws.set_editor_property("default_game_mode", unreal.KochMenuGameMode.static_class())
    les.save_current_level()
    unreal.log(f"setup_story_ui: {MENU_MAP} uses KochMenuGameMode")


def main():
    sound_class("SC_Music")
    sound_class("SC_Voice")
    menu_map()
    here = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else os.path.join(
        unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Scripts", "Unreal", "story")
    with open(os.path.join(here, "import_ink.py"), "r", encoding="utf-8") as f:
        exec(compile(f.read(), "import_ink.py", "exec"), {"__name__": "__main__"})


main()
