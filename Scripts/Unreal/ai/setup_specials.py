# UE 5.8 editor script (R3 AI, bodies R2): the director's special enemies, in a cooked folder because the director
# loads them by path (Source/KochSimulator/AI/KochDirectorSubsystem.cpp, KochSpecialClassPaths). Creates under
# /Game/KochSimulator/Characters/Specials:
#   Audio/S_Charger_Roar, S_Charger_Impact, S_Gasser_Throw (synthesized here, no third-party audio)
#   BP_Enemy_Charger  copy of Azamat's Flanker body, reparented to AKochCharger (riot shield, charge)
#   BP_Enemy_Gasser   copy of the Interceptor body, reparented to AKochGasser (tear gas)
#   BP_Enemy_Hook     copy of BP_Enemy_Pudge (hook enforcer; outside model and name, lore question #9)
#   BP_Enemy_Elite    copy of BP_Enemy_Donk (CS-style elite marksman; name pending, #9)
# Bodies are placeholders until R2 makes each special its own MetaHuman. Idempotent.
# Run (Output Log, Cmd = Python), not during PIE:  py "<repo>/Scripts/Unreal/ai/setup_specials.py"
import math
import os
import random
import struct
import wave

import unreal

ROOT = "/Game/KochSimulator/Characters/Specials"
AUDIO = ROOT + "/Audio"
DEV = "/Game/Developers/Azamat"
RATE = 48000

COPIES = {  # new BP -> (source BP, new parent class or None to keep)
    ROOT + "/BP_Enemy_Charger": (DEV + "/Enemies/Flanker/BP_Enemy_Flanker", "KochCharger"),
    ROOT + "/BP_Enemy_Gasser": (DEV + "/Enemies/Interceptor/BP_Enemy_Interceptor", "KochGasser"),
    ROOT + "/BP_Enemy_Hook": (DEV + "/Pudge/BP_Enemy_Pudge", None),
    ROOT + "/BP_Enemy_Elite": (DEV + "/Donk/BP_Enemy_Donk", None),
}


def log(msg):
    unreal.log("setup_specials: " + msg)


def warn(msg):
    unreal.log_warning("setup_specials: " + msg)


# ---------------------------------------------------------------- sounds

def s_roar():
    # a shouted charge: rough mid-low partials with a rising pitch and grit
    rnd = random.Random(31)
    out, ph = [], 0.0
    for i in range(int(1.0 * RATE)):
        t = i / RATE
        f = 120.0 + 60.0 * t + 8.0 * math.sin(2 * math.pi * 6 * t)
        ph += 2 * math.pi * f / RATE
        env = min(1.0, t / 0.08) * (1.0 - t) ** 0.5
        tone = sum(math.sin(k * ph) / k for k in range(1, 9))
        out.append(0.25 * env * tone + 0.08 * env * rnd.uniform(-1, 1))
    return out


def s_impact():
    # shield into a body or a wall: a heavy thud with a plastic slap
    rnd = random.Random(32)
    out = []
    for i in range(int(0.6 * RATE)):
        t = i / RATE
        thud = math.exp(-t / 0.07) * math.sin(2 * math.pi * (85 - 40 * t) * t)
        slap = 0.6 * math.exp(-t / 0.015) * rnd.uniform(-1, 1)
        out.append(0.8 * thud + slap)
    return out


def s_throw():
    # a canister pin and a short whoosh
    rnd = random.Random(33)
    out = []
    for i in range(int(0.5 * RATE)):
        t = i / RATE
        ping = 0.4 * math.exp(-t / 0.02) * math.sin(2 * math.pi * 3100 * t) if t < 0.1 else 0.0
        tw = t - 0.12
        whoosh = 0.3 * rnd.uniform(-1, 1) * math.sin(math.pi * min(1.0, tw / 0.3)) if 0.0 <= tw < 0.3 else 0.0
        out.append(ping + whoosh)
    return out


SOUNDS = {"S_Charger_Roar": s_roar, "S_Charger_Impact": s_impact, "S_Gasser_Throw": s_throw}


def write_wav(path, samples):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    peak = max(1e-6, max(abs(s) for s in samples))
    gain = 0.9 / peak if peak > 0.9 else 1.0
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s * gain)) * 32000)) for s in samples))


def import_sounds():
    saved = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    tasks = []
    for name, make in SOUNDS.items():
        path = os.path.join(saved, "KochGenerated", "Audio", name + ".wav")
        write_wav(path, make())
        task = unreal.AssetImportTask()
        for k, v in (("filename", path), ("destination_path", AUDIO), ("destination_name", name),
                     ("replace_existing", True), ("automated", True), ("save", True)):
            task.set_editor_property(k, v)
        tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    return {name: unreal.load_asset(AUDIO + "/" + name) for name in SOUNDS}


# ---------------------------------------------------------------- blueprints

def copy_bp(dest, source, parent):
    if not unreal.EditorAssetLibrary.does_asset_exist(dest):
        if not unreal.EditorAssetLibrary.does_asset_exist(source):
            warn("missing source " + source)
            return None
        if not unreal.EditorAssetLibrary.duplicate_asset(source, dest):
            warn("could not copy " + source)
            return None
    bp = unreal.load_asset(dest)
    if parent:
        unreal.BlueprintEditorLibrary.reparent_blueprint(bp, getattr(unreal, parent).static_class())
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    return bp


def set_props(bp, props):
    cdo = unreal.get_default_object(bp.generated_class())
    for k, v in props.items():
        try:
            cdo.set_editor_property(k, v)
        except Exception as e:
            warn("%s.%s not set (%s)" % (bp.get_name(), k, e))
    del cdo   # no Python reference to the old default object across the compile
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, False)


def main():
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_game_world():
        raise RuntimeError("setup_specials: stop PIE first")
    unreal.EditorAssetLibrary.make_directory(AUDIO)
    sounds = import_sounds()
    load = unreal.load_asset
    common = {
        "sound_attenuation": load("/Game/KochSimulator/Combat/Audio/ATT_Gunshot"),
        "ai_controller_class": unreal.AIController.static_class(),
    }
    for dest, (source, parent) in COPIES.items():
        bp = copy_bp(dest, source, parent)
        if bp is None:
            continue
        props = {}
        if parent == "KochCharger":
            props = dict(common, **{
                "display_name": unreal.Text("TODO_LORE: riot charger"),
                "roar_sound": sounds["S_Charger_Roar"],
                "impact_sound": sounds["S_Charger_Impact"],
                "shield_block_sound": load("/Game/KochSimulator/AI/Boss/Audio/S_Boss_ShieldClang"),
                "impact_effects": load("/Game/KochSimulator/Combat/DA_KochImpactEffects"),
                "alert_sound": sounds["S_Charger_Roar"],
            })
        elif parent == "KochGasser":
            props = dict(common, **{
                "display_name": unreal.Text("TODO_LORE: gas grenadier"),
                "throw_sound": sounds["S_Gasser_Throw"],
            })
        if props:
            set_props(bp, props)
        else:
            unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
        log("%s ready" % dest)


main()
