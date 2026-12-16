# UE 5.8 editor script (R4 audio): imports the sounds of make_cinematic_sounds.py into /Game/KochSimulator/Audio/Cinematics
# and puts every cutscene's sounds on its time line (UKochCinematicData::Sounds). Times follow make_cinematics.py: the
# opening's beats are read back from its subtitle lines, so run this after it (it makes the data assets anew).
# Run: KOCH_CINE_WAVS=<dir> UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path>
import os

import unreal

CINE, AUDIO = "/Game/KochSimulator/Narrative/Cinematics", "/Game/KochSimulator/Audio/Cinematics"
STEP = "/Game/Audio/Sounds/Movement/Movement_Footstep-Default_%s_0%d"
COMBAT, GATE = "/Game/KochSimulator/Combat/Audio/", "/Game/KochSimulator/AI/Audio/"
ZOMBIE = "/Game/KochSimulator/Audio/Zombies/"
PACE = 0.5      # s per step of the 150 cm/s walk


def import_wavs(folder):
    tasks = []
    for name in sorted(os.listdir(folder)):
        if name.endswith(".wav"):
            task = unreal.AssetImportTask()
            for key, value in dict(filename=os.path.join(folder, name), destination_path=AUDIO, replace_existing=True, automated=True, save=True).items():
                task.set_editor_property(key, value)
            tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)


def steps(t0, t1, volume=0.5):
    out, i = [], 0
    while t0 + i * PACE < t1:
        out.append((t0 + i * PACE, STEP % ("LR"[i % 2], i % 5 + 1), volume, 0.94 + 0.03 * (i % 4)))
        i += 1
    return out


def cine(name):
    return AUDIO + "/A_Cine_" + name


def scenes():
    lines = unreal.load_asset(CINE + "/CIN_Opening").get_editor_property("lines")
    lane = lines[0].get_editor_property("time") - 0.2
    talk = lines[1].get_editor_property("time") - 0.2
    attack, stab, free = talk + 4.5, talk + 5.8, talk + 8.0
    return {
        "Opening": [(0.0, cine("Outdoor"), 0.7, 1.0), (28.0, cine("Outdoor"), 0.6, 1.0), (0.0, cine("BusArrive"), 0.9, 1.0), (6.1, cine("BusDoor"), 0.9, 1.0),
                    (6.3, cine("BusIdle"), 0.5, 1.0), (9.5, cine("BusLeave"), 0.6, 1.0)] + steps(7.0, 11.2) + steps(12.8, lane - 0.2)
                   + [(lane, GATE + "S_Turnstile_Deny", 0.9, 1.0)] + steps(lane + 1.9, talk - 0.2, 0.4)
                   + [(attack + 0.15, COMBAT + "A_SprayHiss", 0.9, 1.0), (attack + 0.6, COMBAT + "A_Cough_02", 0.9, 0.8), (stab - 0.1, COMBAT + "A_KnifeSwish_02", 0.8, 1.0),
                      (stab + 0.1, COMBAT + "A_KnifeFlesh_Cue", 1.0, 1.0), (stab + 0.15, COMBAT + "A_Voice_Choke01", 0.9, 0.7), (stab + 0.1, cine("LowHit"), 0.6, 1.0),
                      (stab + 1.1, COMBAT + "A_BodyFallHeavy", 1.0, 1.0), (free - 0.3, GATE + "S_Turnstile_Open", 0.9, 1.0)] + steps(free, free + 4.0),
        "BossIntro": [(0.0, cine("Outdoor"), 0.6, 1.0), (0.1, cine("LowHit"), 0.9, 1.0), (0.5, cine("Shield"), 0.9, 0.8), (3.5, cine("LowHit"), 0.7, 1.2),
                      (4.6, COMBAT + "A_Voice_Dyingbreath02", 0.8, 0.6), (6.0, cine("Shield"), 0.7, 1.0)],
        "BossDefeated": [(0.0, cine("Outdoor"), 0.6, 1.0), (0.0, COMBAT + "A_BodyFallHeavy", 0.9, 0.9)] + steps(0.1, 3.0),
        "GiantIntro": [(0.0, cine("LowHit"), 0.9, 0.8), (0.9, ZOMBIE + "A_Brute_Step", 0.9, 0.9), (1.9, ZOMBIE + "A_Brute_Step", 1.0, 0.95), (2.9, ZOMBIE + "A_Brute_Step", 1.0, 1.0),
                       (3.2, cine("LowHit"), 1.0, 1.1), (6.2, cine("LowHit"), 0.8, 0.9)],
        "GiantDefeated": [(0.0, ZOMBIE + "A_Brute_Slam", 0.7, 0.8)] + steps(0.2, 10.6, 0.55),
        "Outro": [(0.0, cine("Outdoor"), 0.9, 1.0)] + steps(0.2, 11.5, 0.45),
    }


def main():
    if os.environ.get("KOCH_CINE_WAVS"):
        import_wavs(os.environ["KOCH_CINE_WAVS"])
    for name, cues in scenes().items():
        data, sounds = unreal.load_asset("%s/CIN_%s" % (CINE, name)), []
        for time, path, volume, pitch in sorted(cues):
            sound = unreal.load_asset(path)
            if not sound:
                unreal.log_error("set_cinematic_sounds: missing " + path)
                continue
            cue = unreal.KochCinematicSound()
            for key, value in dict(time=time, sound=sound, volume=volume, pitch=pitch).items():
                cue.set_editor_property(key, value)
            sounds.append(cue)
        data.set_editor_property("sounds", sounds)
        saved = unreal.EditorAssetLibrary.save_loaded_asset(data, False)
        unreal.log_warning("set_cinematic_sounds: %s %d sounds, saved %s" % (name, len(sounds), saved))


main()
