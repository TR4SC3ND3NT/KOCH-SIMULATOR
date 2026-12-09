# UE 5.8 editor script (R4 UI): imports a campus still as the main-menu backdrop /Game/KochSimulator/UI/Menu/T_MenuBackdrop
# (UI texture: no mips, not streamed). Optional: without it the menu shows a dark KOCH plate. Idempotent (re-import).
# Take the still first, in PIE or -game on L_GreyboxTest (console):
#   koch.SkipIntro 1   (before Play)   then   BugItGo 15350 12950 960 -4 -88   then   HighResShot 1920x1080
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/import_menu_backdrop.py" [path/to/image.png]
# Without a path it takes the newest PNG under Saved/Screenshots.
import glob
import os
import sys

import unreal

DEST = "/Game/KochSimulator/UI/Menu"
NAME = "T_MenuBackdrop"


def newest_screenshot():
    saved = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    shots = glob.glob(os.path.join(saved, "Screenshots", "**", "*.png"), recursive=True)
    return max(shots, key=os.path.getmtime) if shots else ""


def main():
    source = sys.argv[1] if len(sys.argv) > 1 else newest_screenshot()
    if not source or not os.path.isfile(source):
        unreal.log_error("import_menu_backdrop: no image (pass a path, or take a HighResShot first)")
        return
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", source)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", NAME)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    texture = unreal.EditorAssetLibrary.load_asset(f"{DEST}/{NAME}")
    if not texture:
        unreal.log_error(f"import_menu_backdrop: import of {source} failed")
        return
    texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)   # UserInterface2D
    texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    texture.set_editor_property("never_stream", True)
    texture.set_editor_property("srgb", True)
    unreal.EditorAssetLibrary.save_loaded_asset(texture, False)
    unreal.log(f"import_menu_backdrop: {DEST}/{NAME} <- {source}")


main()
