# UE 5.8 editor script (R3 AI, body R2): the KOCH hunter (AKochHunter, identity TODO_LORE) that the director releases
# after the gate. Creates under /Game/KochSimulator/Characters/Hunter (a cooked folder: the director loads it by path):
#   Audio/S_Hunter_Rack, S_Hunter_Blow, S_Hunter_Spot, S_Hunter_Down (synthesized here, no third-party audio)
#   BP_Enemy_Hunter: copy of Azamat's BP_Enemy_Heavy body (the boss uses it too, so he is scaled up to read as a
#   different, bigger man until his own MetaHuman exists), reparented to AKochHunter, slow and loud.
# Idempotent. Run (Output Log, Cmd = Python), not during PIE:  py "<repo>/Scripts/Unreal/ai/setup_hunter.py"
import math
import os
import random
import struct
import wave

import unreal

ROOT = "/Game/KochSimulator/Characters/Hunter"
AUDIO = ROOT + "/Audio"
HEAVY = "/Game/Developers/Azamat/Enemies/Heavy/BP_Enemy_Heavy"
HUNTER_BP = ROOT + "/BP_Enemy_Hunter"
RATE = 48000
BODY_SCALE = 1.12   # ~218 cm from the 195 cm Heavy: a head above every guard


def log(msg):
    unreal.log("setup_hunter: " + msg)


def warn(msg):
    unreal.log_warning("setup_hunter: " + msg)


# ---------------------------------------------------------------- sounds

def s_rack():
    # Pump-action rack: two metallic clacks 0.18 s apart over a short slide noise.
    rnd = random.Random(21)
    out = []
    for i in range(int(0.45 * RATE)):
        t = i / RATE
        v = 0.0
        for t0 in (0.0, 0.18):
            tb = t - t0
            if tb >= 0.0:
                v += 0.7 * math.exp(-tb / 0.012) * (math.sin(2 * math.pi * 2300 * tb) + 0.6 * math.sin(2 * math.pi * 3700 * tb))
        if 0.02 < t < 0.17:
            v += 0.12 * rnd.uniform(-1, 1)
        out.append(0.6 * v)
    return out


def s_blow():
    # Swing whoosh into a heavy body thud.
    rnd = random.Random(22)
    out = []
    for i in range(int(0.55 * RATE)):
        t = i / RATE
        whoosh = 0.25 * rnd.uniform(-1, 1) * math.sin(math.pi * min(1.0, t / 0.3)) if t < 0.3 else 0.0
        tb = t - 0.3
        thud = 0.9 * math.exp(-tb / 0.06) * math.sin(2 * math.pi * (70 - 30 * tb) * tb) if tb >= 0 else 0.0
        out.append(whoosh + thud)
    return out


def s_spot():
    # A low, rough roar: detuned saw-ish partials with a slow swell (no voice recording yet).
    rnd = random.Random(23)
    out, ph1, ph2 = [], 0.0, 0.0
    for i in range(int(1.6 * RATE)):
        t = i / RATE
        f = 70.0 + 18.0 * math.sin(2 * math.pi * 2.3 * t)
        ph1 += 2 * math.pi * f / RATE
        ph2 += 2 * math.pi * f * 1.013 / RATE
        env = min(1.0, t / 0.25) * (1.0 - t / 1.6) ** 0.7
        tone = sum(math.sin(k * ph1) / k + math.sin(k * ph2) / k for k in range(1, 7))
        out.append(0.18 * env * tone + 0.05 * env * rnd.uniform(-1, 1))
    return out


def s_down():
    # A knee and a body hitting the ground: two dull impacts.
    rnd = random.Random(24)
    out = []
    for i in range(int(0.9 * RATE)):
        t = i / RATE
        v = 0.0
        for t0, a in ((0.0, 0.7), (0.35, 1.0)):
            tb = t - t0
            if tb >= 0.0:
                v += a * math.exp(-tb / 0.08) * (math.sin(2 * math.pi * 55 * tb) + 0.3 * rnd.uniform(-1, 1))
        out.append(0.7 * v)
    return out


SOUNDS = {"S_Hunter_Rack": s_rack, "S_Hunter_Blow": s_blow, "S_Hunter_Spot": s_spot, "S_Hunter_Down": s_down}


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


# ---------------------------------------------------------------- blueprint

def make_hunter(sounds):
    if not unreal.EditorAssetLibrary.does_asset_exist(HUNTER_BP):
        if not unreal.EditorAssetLibrary.duplicate_asset(HEAVY, HUNTER_BP):
            raise RuntimeError("could not copy " + HEAVY)
    bp = unreal.load_asset(HUNTER_BP)
    # no get_super_class in 5.8.4 Python; reparenting to the same class is a no-op, so always do it
    unreal.BlueprintEditorLibrary.reparent_blueprint(bp, unreal.KochHunter.static_class())
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(bp.generated_class())
    load = unreal.load_asset
    props = {
        "display_name": unreal.Text("TODO_LORE: the hunter"),
        "rack_sound": sounds["S_Hunter_Rack"],
        "blow_sound": sounds["S_Hunter_Blow"],
        "spot_sound": sounds["S_Hunter_Spot"],
        "downed_sound": sounds["S_Hunter_Down"],
        "blast_sound": load("/Game/Audio/Sounds/Weapons/Shotgun/MSS_Weapons_Shotgun_Fire"),
        "sound_attenuation": load("/Game/KochSimulator/Combat/Audio/ATT_Gunshot"),
        "impact_effects": load("/Game/KochSimulator/Combat/DA_KochImpactEffects"),
        "ai_controller_class": unreal.AIController.static_class(),
        "body_scale": BODY_SCALE,
        "walk_footstep_volume": 1.0,   # his steps are the warning
        "footstep_stride": 190.0,
    }
    for k, v in props.items():
        try:
            cdo.set_editor_property(k, v)
        except Exception as e:
            warn("%s not set (%s)" % (k, e))
    del cdo   # no Python reference to the old default object across the compile
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
    log("%s ready" % HUNTER_BP)
    return bp


def main():
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_game_world():
        raise RuntimeError("setup_hunter: stop PIE first")
    unreal.EditorAssetLibrary.make_directory(AUDIO)
    make_hunter(import_sounds())


main()
