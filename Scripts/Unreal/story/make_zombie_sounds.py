# Offline generator (R4 audio) for the voices of the zombies and the giant: screams, growls, leap, fuse, jump-scare stinger,
# roar, steps, slam. Synthesized (no samples): a glottal pulse with jitter through vowel formants, then roughened with a
# 30-150 Hz amplitude flutter, the band that makes a scream alarming (Arnal et al. 2015, "Human Screams Occupy a Privileged
# Niche in the Communication Soundscape"). Read by UKochZombieComponent and AKochBrute from /Game/KochSimulator/Audio/Zombies.
# 1) python3 (numpy + scipy) Scripts/Unreal/story/make_zombie_sounds.py <out dir>
# 2) KOCH_ZOMBIE_WAVS=<dir> UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path>   (imports them)
import os
import sys
import wave

DEST = "/Game/KochSimulator/Audio/Zombies"


def import_wavs(folder):
    import unreal
    tasks = []
    for name in sorted(os.listdir(folder)):
        if name.endswith(".wav"):
            task = unreal.AssetImportTask()
            for key, value in dict(filename=os.path.join(folder, name), destination_path=DEST, replace_existing=True, automated=True, save=True).items():
                task.set_editor_property(key, value)
            tasks.append(task)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    unreal.log_warning("make_zombie_sounds: %d sounds in %s" % (len(unreal.EditorAssetLibrary.list_assets(DEST)), DEST))


def synthesize(out):
    import numpy as np
    from scipy import signal
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import make_music as mm

    SR = mm.SR
    rng = np.random.default_rng(66)
    VOWELS = {  # formants (Hz), bandwidths, gains
        "a": ((820, 130, 1.0), (1350, 160, 0.8), (2900, 300, 0.55), (3900, 400, 0.35)),
        "e": ((560, 110, 1.0), (1950, 180, 0.8), (2800, 300, 0.6), (3900, 400, 0.35)),
        "o": ((420, 90, 1.0), (800, 110, 0.7), (2400, 300, 0.2), (3200, 400, 0.12)),
        "u": ((300, 80, 1.0), (620, 100, 0.5), (2200, 300, 0.1), (3000, 400, 0.06)),
    }

    def curve(t, points):
        return np.interp(t, *zip(*points))

    def slow_noise(n, rate):
        k = max(2, int(n / SR * rate) + 3)
        return np.interp(np.arange(n) / SR * rate, np.arange(k), rng.uniform(-1, 1, k))

    def vowel(x, name, size):
        y = np.zeros_like(x)
        for f, bw, g in VOWELS[name]:
            b, a = signal.iirpeak(min(f * size, SR * 0.45), f / bw, fs=SR)
            y += g * signal.lfilter(b, a, x)
        return y

    def voice(seconds, pitch, loud, vowels, size=1.0, jitter=0.03, sub=0.3, rough=(70.0, 0.6), breath=0.25, drive=3.0):
        """pitch, loud: [(s, value)]; vowels: [(s, name)] cross-faded; size < 1 = a bigger throat."""
        t = mm.t_axis(seconds)
        n = len(t)
        f = curve(t, pitch) * (1.0 + jitter * slow_noise(n, 45.0) + 0.6 * jitter * slow_noise(n, 11.0))
        ph = np.cumsum(f) / SR
        saw = 2.0 * (ph % 1.0) - 1.0
        pulse = saw + sub * np.sign(np.sin(np.pi * ph)) * np.abs(saw) + 0.35 * (2.0 * ((ph * 1.498) % 1.0) - 1.0)   # torn cords: a second, sour voice
        x = pulse + breath * 2.0 * rng.uniform(-1, 1, n)
        y = np.zeros(n)
        times = [v[0] for v in vowels]
        for i, (_, name) in enumerate(vowels):
            mix = np.interp(t, times, [1.0 if j == i else 0.0 for j in range(len(vowels))]) if len(vowels) > 1 else 1.0
            y += vowel(x, name, size) * mix
        rate, depth = rough
        flutter = 1.0 - depth * (0.5 + 0.5 * np.sin(2 * np.pi * np.cumsum(rate * (1.0 + 0.25 * slow_noise(n, 9.0))) / SR))
        y = y / np.max(np.abs(y)) * flutter
        y = np.tanh(drive * y) * curve(t, loud)
        return mm.highpass(y, 60)

    def room(x, seconds=0.9, wet=0.22, dark=3500):
        """a hard corridor"""
        n = int(seconds * SR)
        tail = mm.lowpass(rng.normal(0, 1, n), dark) * np.exp(-np.arange(n) / SR / (seconds / 5.0))
        tail /= np.sqrt(np.sum(tail ** 2))
        x = np.concatenate([x, np.zeros(n)])
        return x + wet * signal.fftconvolve(x, tail)[:len(x)] * 2.0

    def thump(f0, f1, decay, seconds, click=0.4):
        t = mm.t_axis(seconds)
        x = np.sin(2 * np.pi * np.cumsum(f1 + (f0 - f1) * np.exp(-t / 0.035)) / SR) * np.exp(-t / decay)
        return x + click * mm.lowpass(rng.uniform(-1, 1, len(t)), 1400) * np.exp(-t / 0.03)

    def rubble(seconds, decay):
        t = mm.t_axis(seconds)
        x = mm.lowpass(mm.highpass(rng.uniform(-1, 1, len(t)), 250), 3200) * np.exp(-t / decay) * (0.5 + 0.5 * np.abs(slow_noise(len(t), 60.0)))
        return x

    def mix(*parts):
        n = max(int(at * SR) + len(x) for at, x in parts)
        y = np.zeros(n)
        for at, x in parts:
            y[int(at * SR):int(at * SR) + len(x)] += x
        return y

    def scream(p, seconds, size=1.0, rate=85.0):
        e = seconds
        a = voice(e, [(0, 380 * p), (0.12, 900 * p), (e * 0.45, 1120 * p), (e * 0.75, 960 * p), (e, 420 * p)],
                  [(0, 0), (0.04, 1), (e * 0.7, 0.9), (e, 0)], [(0, "e"), (0.3, "a"), (e, "o")], size, 0.022, 0.35, (rate, 0.6), 0.10, 3.0)
        b = voice(e, [(0, 300 * p), (0.15, 655 * p), (e * 0.5, 770 * p), (e, 260 * p)],
                  [(0, 0), (0.08, 0.6), (e * 0.8, 0.5), (e, 0)], [(0, "a"), (e, "a")], size * 0.9, 0.03, 0.4, (43.0, 0.5), 0.15, 2.5)
        low = voice(e, [(0, 90), (e * 0.5, 120), (e, 60)], [(0, 0), (0.1, 0.45), (e, 0)], [(0, "o"), (e, "a")], 0.8, 0.08, 0.6, (27.0, 0.8), 0.4, 4.0)
        return room(a + b + low, 1.4, 0.3, 5000)

    def growl(f, seconds, v0, v1, size, rate):
        e = seconds
        return room(voice(e, [(0, f * 0.85), (e * 0.35, f * 1.15), (e, f * 0.7)], [(0, 0), (0.12, 0.8), (e * 0.5, 1), (e, 0)],
                          [(0, v0), (e, v1)], size, 0.07, 0.8, (rate, 0.8), 0.22, 3.0), 0.6, 0.12)

    # he starts: a torn cluster of high strings on a low hit, at full level from the first millisecond
    t = mm.t_axis(1.9)
    cluster = sum(np.sign(np.sin(2 * np.pi * f * t * (1 + 0.004 * np.sin(2 * np.pi * (6 + i) * t)))) for i, f in enumerate((988, 1047, 1109, 1480, 1568, 2093, 2217)))
    cluster = mm.lowpass(mm.highpass(cluster, 500), 6500) * np.exp(-t / 0.45) * (0.7 + 0.3 * np.sign(np.sin(2 * np.pi * 14 * t)))
    stinger = room(0.28 * cluster + mix((0, 1.6 * thump(120, 34, 0.5, 1.9, 0.9))) + 0.5 * voice(1.9, [(0, 700), (0.2, 1300), (1.9, 500)], [(0, 1), (0.5, 0.7), (1.9, 0)], [(0, "e"), (1.9, "a")], 1.0, 0.06, 0.5, (90, 0.8), 0.6, 5.0), 2.2, 0.35, 5000)

    roar = voice(2.6, [(0, 62), (0.35, 118), (1.2, 104), (2.6, 48)], [(0, 0), (0.15, 1), (1.6, 0.95), (2.6, 0)], [(0, "u"), (0.4, "a"), (1.8, "a"), (2.6, "o")], 0.62, 0.05, 0.8, (31.0, 0.6), 0.2, 3.5)
    roar = roar + 0.7 * voice(2.6, [(0, 130), (0.4, 260), (1.3, 225), (2.6, 90)], [(0, 0), (0.2, 1), (1.6, 0.9), (2.6, 0)], [(0, "o"), (0.4, "a"), (2.6, "o")], 0.7, 0.05, 0.6, (58.0, 0.7), 0.3, 3.0)
    roar = room(roar + 0.5 * mm.lowpass(rng.uniform(-1, 1, len(roar)), 90) * np.interp(np.arange(len(roar)) / SR, [0, 0.3, 1.8, 2.6], [0, 4, 3, 0]), 2.2, 0.4, 2800)
    grunt = room(voice(0.75, [(0, 150), (0.1, 190), (0.75, 70)], [(0, 0), (0.03, 1), (0.35, 0.8), (0.75, 0)], [(0, "a"), (0.75, "u")], 0.66, 0.07, 0.8, (36.0, 0.6), 0.6, 4.5), 0.9, 0.2, 2800)
    t = mm.t_axis(0.55)
    swing = signal.lfilter(*signal.butter(2, (160 / (SR / 2), 900 / (SR / 2)), "band"), rng.uniform(-1, 1, len(t))) * np.sin(np.pi * np.clip(t / 0.5, 0, 1)) ** 2
    fuse_e = 0.95
    beeps = mm.t_axis(fuse_e)
    fuse = voice(fuse_e, [(0, 240), (fuse_e, 1250)], [(0, 0.3), (fuse_e * 0.9, 1), (fuse_e, 0)], [(0, "u"), (0.4, "a"), (fuse_e, "e")], 1.0, 0.05, 0.5, (60.0, 0.8), 0.6, 4.5) \
        + 0.35 * mm.highpass(rng.uniform(-1, 1, len(beeps)), 2500) * (beeps / fuse_e) ** 2

    sounds = {
        "A_Z_Scream_01": (scream(1.0, 1.7), 0.95),
        "A_Z_Scream_02": (scream(1.22, 1.35, 1.08, 110.0), 0.95),
        "A_Z_Scream_03": (scream(0.82, 2.1, 0.92, 62.0), 0.95),
        "A_Z_Growl_01": (growl(82, 1.5, "o", "a", 0.9, 24.0), 0.7),
        "A_Z_Growl_02": (growl(105, 1.1, "a", "u", 0.95, 31.0), 0.7),
        "A_Z_Growl_03": (growl(64, 2.0, "u", "o", 0.85, 19.0), 0.7),
        "A_Z_Growl_04": (growl(128, 0.9, "e", "o", 1.0, 37.0), 0.7),
        "A_Z_Leap": (room(voice(0.8, [(0, 210), (0.3, 330), (0.5, 640), (0.8, 380)], [(0, 0), (0.05, 0.6), (0.4, 1), (0.8, 0)], [(0, "o"), (0.35, "a"), (0.8, "e")], 1.0, 0.06, 0.7, (48.0, 0.8), 0.6, 4.5), 0.8, 0.2), 0.9),
        "A_Z_Fuse": (fuse, 0.9),
        "A_Z_Stinger": (stinger, 0.95),
        "A_Brute_Roar": (roar, 0.97),
        "A_Brute_Grunt": (grunt, 0.9),
        "A_Brute_Step": (room(thump(85, 32, 0.16, 0.5, 0.5) + 0.12 * rubble(0.5, 0.1), 0.7, 0.2, 1200), 0.85),
        "A_Brute_Slam": (room(1.3 * thump(130, 28, 0.42, 1.4, 1.2) + 0.7 * rubble(1.4, 0.3), 1.6, 0.35, 2500), 0.97),
        "A_Brute_Swing": (swing, 0.8),
    }
    os.makedirs(out, exist_ok=True)
    for name, (x, peak) in sounds.items():
        fade = int(0.01 * SR)
        x = np.array(x)
        x[-fade:] *= np.linspace(1, 0, fade)
        with wave.open(os.path.join(out, name + ".wav"), "wb") as w:     # mono: placed in the world
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(SR)
            w.writeframes((x / np.max(np.abs(x)) * peak * 32000).astype(np.int16).tobytes())


if os.environ.get("KOCH_ZOMBIE_WAVS"):
    import_wavs(os.environ["KOCH_ZOMBIE_WAVS"])
elif __name__ == "__main__":
    synthesize(sys.argv[1])
