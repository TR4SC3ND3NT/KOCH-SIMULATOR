# UE 5.8 editor script (R4 story): synthesises the placeholder PA chime, radio squelch and menu clips (no recordings, no
# licences) and imports them to /Game/KochSimulator/Audio/Narrative: S_PA_Chime, S_Radio_On, S_Radio_Off (sound class
# SC_Voice = Dialogue volume) and S_UI_Hover, S_UI_Click (Effects). UKochUISettings points at them; Ink uses #pre:pa_chime.
# Idempotent (re-import). Replace with recorded/licensed sounds later by importing over the same names.
# Run (Output Log, Cmd = Python): py "<repo>/Scripts/Unreal/story/make_narrative_sounds.py"
import math
import os
import random
import struct
import tempfile
import wave

import unreal

DEST = "/Game/KochSimulator/Audio/Narrative"
VOICE_CLASS = "/Game/KochSimulator/Audio/SC_Voice"
RATE = 48000


def write_wav(path, samples):
    peak = max(1e-6, max(abs(s) for s in samples))
    scale = 0.85 / peak
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s * scale)) * 32767)) for s in samples))


def bell(freq, t):
    # struck-bell partials (1, 2.76, 5.4) with faster decay on the higher ones, soft 4 ms attack
    attack = min(1.0, t / 0.004)
    return attack * (math.sin(2 * math.pi * freq * t) * math.exp(-t * 2.2)
                     + 0.35 * math.sin(2 * math.pi * freq * 2.76 * t) * math.exp(-t * 4.5)
                     + 0.12 * math.sin(2 * math.pi * freq * 5.4 * t) * math.exp(-t * 9.0))


def pa_chime():
    # two-note "ding-dong" (G5 then D#5), 1.8 s, through a little band-limiting like a campus horn speaker
    n = int(RATE * 1.8)
    out = []
    lp = 0.0
    for i in range(n):
        t = i / RATE
        s = bell(784.0, t)
        if t >= 0.55:
            s += bell(622.0, t - 0.55)
        lp += 0.35 * (s - lp)
        out.append(lp)
    return out


def squelch(seconds, click_at_end):
    # band-passed noise burst with a fast decay and a key click: the sound of a handheld radio opening / closing
    rng = random.Random(7 if click_at_end else 3)
    n = int(RATE * seconds)
    out = []
    lp = hp_prev_in = hp_out = 0.0
    for i in range(n):
        t = i / RATE
        noise = rng.uniform(-1.0, 1.0)
        lp += 0.45 * (noise - lp)                  # low-pass ~6 kHz
        hp_out = 0.97 * (hp_out + lp - hp_prev_in)  # high-pass ~250 Hz
        hp_prev_in = lp
        env = math.exp(-t * (14.0 if click_at_end else 9.0))
        click = 0.0
        click_t = (seconds - 0.012) if click_at_end else 0.0
        if 0.0 <= t - click_t < 0.004:
            click = 1.6 * math.sin(2 * math.pi * 1800.0 * (t - click_t))
        out.append(hp_out * env * 0.9 + click)
    return out


def ui_tick(freq, seconds, decay, body):
    # menu hover / click: a short damped sine tick plus a low body thump for the click
    n = int(RATE * seconds)
    out = []
    for i in range(n):
        t = i / RATE
        attack = min(1.0, t / 0.0015)
        s = attack * math.sin(2 * math.pi * freq * t) * math.exp(-t * decay)
        if body:
            s += 0.8 * attack * math.sin(2 * math.pi * 140.0 * t) * math.exp(-t * 45.0)
        out.append(s)
    return out


def import_sound(name, samples, sound_class=VOICE_CLASS):
    path = os.path.join(tempfile.gettempdir(), name + ".wav")
    write_wav(path, samples)
    task = unreal.AssetImportTask()
    task.set_editor_property("filename", path)
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("destination_name", name)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("automated", True)
    task.set_editor_property("save", False)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    sound = unreal.EditorAssetLibrary.load_asset(f"{DEST}/{name}")
    if not sound:
        unreal.log_error(f"make_narrative_sounds: import of {name} failed")
        return
    if sound_class:
        cls = unreal.EditorAssetLibrary.load_asset(sound_class)
        if cls:
            sound.set_editor_property("sound_class_object", cls)
    unreal.EditorAssetLibrary.save_loaded_asset(sound, False)
    unreal.log(f"make_narrative_sounds: {DEST}/{name}")


def main():
    import_sound("S_PA_Chime", pa_chime())
    import_sound("S_Radio_On", squelch(0.22, False))
    import_sound("S_Radio_Off", squelch(0.28, True))
    # menu sounds use the default sound class (Effects volume)
    import_sound("S_UI_Hover", ui_tick(2600.0, 0.035, 160.0, False), None)
    import_sound("S_UI_Click", ui_tick(1900.0, 0.08, 70.0, True), None)


main()
