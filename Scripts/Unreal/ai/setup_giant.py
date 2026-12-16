# UE 5.8 editor script (R3 AI, body R2): the giant of Block C's fourth floor, /Game/KochSimulator/Characters/Specials/
# BP_Boss_Giant: a copy of the Heavy's body reparented to AKochBrute (Source/KochSimulator/AI/KochBrute.h). The size, the
# posture and the moves are in C++; AKochEncounter AI_Enc_Giant (setup_encounters.py) spawns him. Idempotent.
# Run: UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path to this file>
import unreal

DEST = "/Game/KochSimulator/Characters/Specials/BP_Boss_Giant"
SOURCE = "/Game/Developers/Azamat/Enemies/Heavy/BP_Enemy_Heavy"
TUNING = {"Easy": 900.0, "Medium": 1400.0, "Hard": 2000.0}      # health; the encounter multiplies it


def main():
    eal = unreal.EditorAssetLibrary
    if not eal.does_asset_exist(DEST) and not eal.duplicate_asset(SOURCE, DEST):
        raise RuntimeError("setup_giant: could not copy " + SOURCE)
    bp = unreal.load_asset(DEST)
    unreal.BlueprintEditorLibrary.reparent_blueprint(bp, unreal.KochBrute.static_class())
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(bp.generated_class())
    tuning = cdo.get_editor_property("tuning")
    for level, health in TUNING.items():
        key = getattr(unreal.KochDifficulty, level.upper())
        row = tuning.get(key) or unreal.KochEnemyTuning()
        row.set_editor_property("max_health", health)
        tuning[key] = row
    for key, value in dict(tuning=tuning, ai_controller_class=unreal.AIController.static_class(), body_scale=1.42,
                           sound_attenuation=unreal.load_asset("/Game/KochSimulator/Combat/Audio/ATT_Gunshot"),
                           display_name=unreal.Text("The Giant")).items():
        cdo.set_editor_property(key, value)
    del cdo
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    ok = eal.save_loaded_asset(bp, False)
    cdo = unreal.get_default_object(bp.generated_class())
    unreal.log_warning("setup_giant: saved=%s parent=%s health=%s" % (ok, cdo.get_class().get_super_class().get_name() if hasattr(cdo.get_class(), "get_super_class") else "?",
                       {str(k): v.get_editor_property("max_health") for k, v in cdo.get_editor_property("tuning").items()}))


main()
