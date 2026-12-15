# UE 5.8 editor script (R2 game shell): imports the key-art stills of the loading screen into /Game/KochSimulator/UI/Loading
# (cooked folder) as UI textures (no mips, never streamed, so the movie player never shows a blurry mip):
#   docs/checkpoints/cp4/keyart.jpg -> T_Loading_KeyArt, yard.jpg -> T_Loading_Yard, block_c_hall.jpg -> T_Loading_BlockCHall
# UKochLoadingScreenSubsystem (Source/KochSimulator/UI/KochLoadingScreen.cpp) loads them by these paths and rotates them;
# a Continue / chapter load shows that save's own screenshot instead. Idempotent (re-import replaces).
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/import_loading_images.py"
import os

import unreal

DEST = "/Game/KochSimulator/UI/Loading"
IMAGES = [
    ("keyart.jpg", "T_Loading_KeyArt"),
    ("yard.jpg", "T_Loading_Yard"),
    ("block_c_hall.jpg", "T_Loading_BlockCHall"),
]
# fresh in-game location shots win when they exist (Saved/LoadingShots, taken with -KochShots from the current build:
# no HUD, current materials); the Checkpoint 4 frames are only the fallback
FRESH = {"T_Loading_KeyArt": "gate.png", "T_Loading_Yard": "yard.png", "T_Loading_BlockCHall": "garden.png"}


def main():
    project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    source_dir = os.path.join(project, "docs", "checkpoints", "cp4")
    tasks = []
    fresh_dir = os.path.join(project, "Saved", "LoadingShots")
    for file_name, asset_name in IMAGES:
        source = os.path.join(source_dir, file_name)
        fresh = os.path.join(fresh_dir, FRESH.get(asset_name, ""))
        if os.path.isfile(fresh):
            source = fresh
        if not os.path.isfile(source):
            unreal.log_warning(f"import_loading_images: missing {source}, skipped")
            continue
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", source)
        task.set_editor_property("destination_path", DEST)
        task.set_editor_property("destination_name", asset_name)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", False)
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)

    for _, asset_name in IMAGES:
        path = f"{DEST}/{asset_name}"
        texture = unreal.EditorAssetLibrary.load_asset(path)
        if not texture:
            unreal.log_error(f"import_loading_images: {path} was not imported")
            continue
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)  # UserInterface2D
        texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        texture.set_editor_property("never_stream", True)
        texture.set_editor_property("srgb", True)
        if unreal.EditorAssetLibrary.save_loaded_asset(texture, False):
            unreal.log(f"import_loading_images: {path}")
        else:
            unreal.log_error(f"import_loading_images: could not save {path} (read-only? unlock it first)")


main()
