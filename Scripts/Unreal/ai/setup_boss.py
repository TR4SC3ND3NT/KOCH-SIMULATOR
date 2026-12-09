# UE 5.8 editor script (R3 AI): the first boss (KOCH security chief, identity TODO_LORE) and his arena in the yard.
# Creates under /Game/KochSimulator/AI/Boss:
#   Audio/S_Boss_Telegraph, S_Boss_ShieldClang, S_Boss_Stagger, S_Boss_Whistle, S_K9_Bark, S_K9_Bite (synthesized here,
#   no third-party audio), BP_KochK9 (child of AKochK9), BP_Boss_SecurityChief (copy of Azamat's BP_Enemy_Heavy body,
#   reparented to AKochBoss; carbine/shotgun sounds from the template weapon audio, more health).
# Places AI_BossArena in the yard (tag KochAI:Boss, not spatially loaded; heights are hints, projected at run time).
# The fight only runs with "koch.Boss 1". Idempotent. Run (Output Log, Cmd = Python), not during PIE:
#   py "<repo>/Scripts/Unreal/ai/setup_boss.py"
import math
import os
import random
import struct
import wave

import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
ROOT = "/Game/KochSimulator/AI/Boss"
AUDIO = ROOT + "/Audio"
HEAVY = "/Game/Developers/Azamat/Enemies/Heavy/BP_Enemy_Heavy"
BOSS_BP = ROOT + "/BP_Boss_SecurityChief"
K9_BP = ROOT + "/BP_KochK9"
TAG = "KochAI:Boss"
# Yard arena: past the yard checkpoint (16000, 3000) so a respawn there does not start the fight in his face.
ARENA = (16300.0, 1800.0, 535.0)        # x, y, hint z (yard ground 535, fixed in PIE)
ARENA_EXTENT = (600.0, 600.0, 600.0)
BOSS_SPAWN_LOCAL = (0.0, -900.0, 0.0)   # further along towards the hall
HEALTH = {"EASY": 900.0, "MEDIUM": 1300.0, "HARD": 1800.0}
RATE = 48000


def log(msg):
    unreal.log("setup_boss: " + msg)


def warn(msg):
    unreal.log_warning("setup_boss: " + msg)


# ---------------------------------------------------------------- sounds

def env(t, a, d):
    return min(1.0, t / a) * math.exp(-t / d)


def s_telegraph():
    # Rising electronic chirp with a hiss: "he is about to fire".
    rnd = random.Random(3)
    out, ph = [], 0.0
    for i in range(int(0.5 * RATE)):
        t = i / RATE
        f = 600.0 + 1600.0 * (t / 0.5) ** 1.5
        ph += 2 * math.pi * f / RATE
        out.append(0.45 * min(1.0, t / 0.01) * (math.sin(ph) + 0.3 * math.sin(2 * ph)) * (1 - t / 0.5) ** 0.3
                   + 0.08 * rnd.uniform(-1, 1) * (t / 0.5))
    return out


def s_clang():
    # Bullet on a steel riot shield: inharmonic partials ringing out over a sharp transient.
    rnd = random.Random(5)
    parts = [(520, 0.25, 0.5), (1310, 0.2, 0.35), (2470, 0.15, 0.22), (3900, 0.1, 0.12)]
    out = []
    for i in range(int(0.7 * RATE)):
        t = i / RATE
        v = sum(a * math.exp(-t / d) * math.sin(2 * math.pi * f * t) for f, a, d in parts)
        v += 0.6 * rnd.uniform(-1, 1) * math.exp(-t / 0.006)
        out.append(0.8 * v)
    return out


def s_stagger():
    # Heavy body hit: low thud plus a short armour rattle.
    rnd = random.Random(9)
    return [0.7 * math.exp(-t / 0.12) * math.sin(2 * math.pi * (70 + 40 * math.exp(-t / 0.05)) * t)
            + 0.25 * rnd.uniform(-1, 1) * math.exp(-t / 0.05)
            for t in (i / RATE for i in range(int(0.5 * RATE)))]


def s_whistle():
    # Two-note handler whistle.
    out, ph = [], 0.0
    for i in range(int(0.75 * RATE)):
        t = i / RATE
        f = 2300.0 if t < 0.3 else 2900.0
        ph += 2 * math.pi * f / RATE
        a = min(1.0, (t % 0.375) / 0.02) * min(1.0, (0.375 - (t % 0.375)) / 0.04)
        out.append(0.35 * a * math.sin(ph))
    return out


def s_bark():
    # Two rough barks: a noisy formant burst with a falling pitch.
    rnd = random.Random(11)
    out, ph = [], 0.0
    for i in range(int(0.6 * RATE)):
        t = i / RATE
        tb = t if t < 0.25 else t - 0.3
        if tb < 0 or tb > 0.18:
            out.append(0.0)
            continue
        f = 520.0 - 900.0 * tb
        ph += 2 * math.pi * f / RATE
        a = min(1.0, tb / 0.01) * math.exp(-tb / 0.07)
        out.append(0.6 * a * (0.6 * math.copysign(1.0, math.sin(ph)) * 0.5 + 0.5 * rnd.uniform(-1, 1)))
    return out


def s_bite():
    rnd = random.Random(13)
    return [0.7 * rnd.uniform(-1, 1) * math.exp(-t / 0.02) for t in (i / RATE for i in range(int(0.15 * RATE)))]


SOUNDS = {
    "S_Boss_Telegraph": s_telegraph, "S_Boss_ShieldClang": s_clang, "S_Boss_Stagger": s_stagger,
    "S_Boss_Whistle": s_whistle, "S_K9_Bark": s_bark, "S_K9_Bite": s_bite,
}


def write_wav(path, samples):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32000)) for s in samples))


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

def child_bp(path, parent_class):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.load_asset(path)
    f = unreal.BlueprintFactory()
    f.set_editor_property("parent_class", parent_class)
    folder, name = path.rsplit("/", 1)
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Blueprint, f)


def save(asset):
    unreal.EditorAssetLibrary.save_loaded_asset(asset, False)


def make_k9(sounds):
    bp = child_bp(K9_BP, unreal.KochK9.static_class())
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("bark_sound", sounds["S_K9_Bark"])
    cdo.set_editor_property("bite_sound", sounds["S_K9_Bite"])
    del cdo   # no Python reference to the old default object across the compile
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)
    return bp


def make_boss(sounds, k9):
    if not unreal.EditorAssetLibrary.does_asset_exist(BOSS_BP):
        unreal.EditorAssetLibrary.duplicate_asset(HEAVY, BOSS_BP)
    bp = unreal.load_asset(BOSS_BP)
    # no get_super_class in 5.8.4 Python; reparenting to the same class is a no-op, so always do it
    unreal.BlueprintEditorLibrary.reparent_blueprint(bp, unreal.KochBoss.static_class())
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    cdo = unreal.get_default_object(bp.generated_class())
    load = unreal.load_asset
    props = {
        "boss_name": unreal.Text("TODO_LORE: security chief name"),
        "display_name": unreal.Text("TODO_LORE: security chief name"),
        "k9_class": k9.generated_class(),
        "telegraph_sound": sounds["S_Boss_Telegraph"],
        "shield_block_sound": sounds["S_Boss_ShieldClang"],
        "stagger_sound": sounds["S_Boss_Stagger"],
        "whistle_sound": sounds["S_Boss_Whistle"],
        "shotgun_sound": load("/Game/Audio/Sounds/Weapons/Shotgun/MSS_Weapons_Shotgun_Fire"),
        "carbine_sound": load("/Game/Audio/Sounds/Weapons/Rifle/MSS_Weapons_Rifle_Fire"),
        "sound_attenuation": load("/Game/KochSimulator/Combat/Audio/ATT_Gunshot"),
        "impact_effects": load("/Game/KochSimulator/Combat/DA_KochImpactEffects"),
        "ai_controller_class": unreal.AIController.static_class(),
    }
    for k, v in props.items():
        try:
            cdo.set_editor_property(k, v)
        except Exception as e:
            warn("%s not set (%s)" % (k, e))
    tuning = cdo.get_editor_property("tuning")
    for diff, hp in HEALTH.items():
        key = getattr(unreal.KochDifficulty, diff)
        t = tuning[key] if key in tuning else unreal.KochEnemyTuning()
        t.set_editor_property("max_health", hp)
        t.set_editor_property("run_speed", 380.0)
        tuning[key] = t
    cdo.set_editor_property("tuning", tuning)
    del cdo, tuning   # no Python reference to the old default object across the compile
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    save(bp)
    return bp


# ---------------------------------------------------------------- arena

def place_arena(boss):
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for a in eas.get_all_level_actors():
        if TAG in [str(t) for t in a.get_editor_property("tags")]:
            eas.destroy_actor(a)
    x, y, z = ARENA
    arena = eas.spawn_actor_from_class(unreal.KochBossArena, unreal.Vector(x, y, z + 100.0), unreal.Rotator(0.0, 0.0, 0.0))
    arena.set_actor_label("AI_BossArena")
    arena.set_folder_path("AI/Boss")
    arena.set_editor_property("tags", [TAG])
    arena.set_editor_property("is_spatially_loaded", False)
    arena.set_editor_property("boss_class", boss.generated_class())
    arena.get_editor_property("trigger").set_editor_property("box_extent", unreal.Vector(*ARENA_EXTENT))
    arena.get_editor_property("boss_spawn").set_editor_property("relative_location", unreal.Vector(*BOSS_SPAWN_LOCAL))
    log("AI_BossArena at (%.0f, %.0f, hint %.0f); boss spawns at local %s" % (x, y, z, BOSS_SPAWN_LOCAL))


def main():
    ues = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if ues.get_game_world():
        raise RuntimeError("setup_boss: stop PIE first")
    sounds = import_sounds()
    k9 = make_k9(sounds)
    boss = make_boss(sounds, k9)
    if ues.get_editor_world().get_path_name().split(".")[0] != LEVEL:
        unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(LEVEL)
    place_arena(boss)
    unreal.EditorLoadingAndSavingUtils.save_dirty_packages(True, True)
    log("done; 'koch.Boss 1' then walk into the yard past the yard checkpoint")


main()
