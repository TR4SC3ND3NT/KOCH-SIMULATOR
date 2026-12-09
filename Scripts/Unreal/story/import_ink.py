# UE 5.8 editor script (R4 story): compiles every Narrative/Ink/*.ink (repo root) with Inkpot's inklecate and stores
# the result in /Game/KochSimulator/Narrative/Ink/INK_<Name> (UInkpotStoryAsset). Idempotent: re-run after editing a
# .ink file. UKochInkDialogue plays INK_Prologue (UKochUISettings::PrologueStory).
# Why not Inkpot's own importer: its inklecate is a .NET 5 app and this PC has no .NET 5 runtime; the engine's bundled
# .NET runs it with DOTNET_ROLL_FORWARD=LatestMajor, which only a subprocess can set cleanly.
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/import_ink.py"
import glob
import os
import subprocess
import tempfile

import unreal

DEST = "/Game/KochSimulator/Narrative/Ink"


def full(path):
    return os.path.normpath(unreal.Paths.convert_relative_path_to_full(path))


def dotnet_root():
    base = os.path.join(full(unreal.Paths.engine_dir()), "Binaries", "ThirdParty", "DotNet")
    roots = sorted(glob.glob(os.path.join(base, "*", "win-x64")))
    return roots[-1] if roots else ""


def compile_ink(inklecate, source):
    out_path = os.path.join(tempfile.gettempdir(), "koch_ink_" + os.path.splitext(os.path.basename(source))[0] + ".json")
    env = dict(os.environ)
    root = dotnet_root()
    if root:
        env["DOTNET_ROOT"] = root
        env["DOTNET_ROLL_FORWARD"] = "LatestMajor"
    result = subprocess.run([inklecate, "-o", out_path, source], env=env, capture_output=True, text=True,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if result.returncode != 0 or not os.path.isfile(out_path):
        unreal.log_error(f"import_ink: inklecate failed for {source}:\n{result.stdout}\n{result.stderr}")
        return None
    with open(out_path, "r", encoding="utf-8-sig") as f:   # inklecate writes a BOM
        return f.read()


def story_asset(name):
    path = f"{DEST}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.EditorAssetLibrary.load_asset(path)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.InkpotStoryAsset.static_class())
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, DEST, unreal.InkpotStoryAsset, factory)


def main():
    project = full(unreal.Paths.project_dir())
    inklecate = os.path.join(project, "Plugins", "Inkpot", "ThirdParty", "InkCommandLine", "windows", "inklecate.exe")
    if not hasattr(unreal, "InkpotStoryAsset") or not os.path.isfile(inklecate):
        unreal.log_error("import_ink: the Inkpot plugin is not enabled/checked out (Plugins/Inkpot).")
        return
    sources = sorted(glob.glob(os.path.join(project, "Narrative", "Ink", "*.ink")))
    if not sources:
        unreal.log_warning("import_ink: no .ink files in Narrative/Ink")
    for source in sources:
        name = "INK_" + os.path.splitext(os.path.basename(source))[0]
        compiled = compile_ink(inklecate, source)
        if compiled is None:
            continue
        asset = story_asset(name)
        if asset is None:
            unreal.log_error(f"import_ink: could not create {DEST}/{name}")
            continue
        with open(source, "r", encoding="utf-8-sig") as f:
            asset.set_source(f.read())
        asset.set_compiled_json(compiled)
        unreal.EditorAssetLibrary.save_loaded_asset(asset, False)
        unreal.log(f"import_ink: {DEST}/{name} <- {os.path.basename(source)} ({len(compiled)} chars of JSON)")


main()
