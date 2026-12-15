# UE 5.8 editor script: draft display names (kill feed, boss bar) for the boss, the hunter and the specials, without
# re-running their setup scripts (setup_boss.py would also re-place the arena). Draft names: docs/lore/proposals.
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/set_enemy_names.py"
import unreal

NAMES = {
    "/Game/KochSimulator/AI/Boss/BP_Boss_SecurityChief": {"boss_name": "Security Chief Dorn", "display_name": "Security Chief Dorn"},
    "/Game/KochSimulator/Characters/Hunter/BP_Enemy_Hunter": {"display_name": "The Cleaner"},
    "/Game/KochSimulator/Characters/Specials/BP_Enemy_Charger": {"display_name": "Riot Unit"},
    "/Game/KochSimulator/Characters/Specials/BP_Enemy_Gasser": {"display_name": "Gas Grenadier"},
    "/Game/KochSimulator/Characters/Specials/BP_Enemy_Elite": {"display_name": "KOCH Marksman"},
    "/Game/KochSimulator/Characters/Specials/BP_Enemy_Hook": {"display_name": "Hook Enforcer"},
}

for path, props in NAMES.items():
    bp = unreal.load_asset(path)
    if bp is None:
        unreal.log_warning("set_enemy_names: missing " + path)
        continue
    cdo = unreal.get_default_object(bp.generated_class())
    for k, v in props.items():
        try:
            cdo.set_editor_property(k, unreal.Text(v))
        except Exception as e:
            unreal.log_warning("set_enemy_names: %s.%s (%s)" % (path, k, e))
    del cdo
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    ok = unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
    unreal.log("set_enemy_names: %s saved=%s" % (path, ok))
