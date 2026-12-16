# Offline generator (R4 audio) for the adaptive score: four loopable stems of one piece (same key, tempo and length)
# and three stingers, synthesized from scratch (no samples, no third-party audio, no AI-generated music), written as
# 48 kHz stereo WAVs to <out>. UKochMusicSubsystem crossfades the stems; Scripts/Unreal/story/import_music.py imports them.
# D minor, 92 BPM, 32 bars (~83 s) per loop; tails wrap round to the start so the loop has no seam.
# Run with any Python 3 that has numpy and scipy, e.g. Unreal's own with the shared libs:
#   set PYTHONPATH=D:\EG\pylibs
#   "%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe" Scripts/Unreal/story/make_music.py Saved/KochGenerated/Music
import os
import sys
import wave

import numpy as np
from scipy import signal

SR = 48000
BPM = 92.0
BEAT = 60.0 / BPM
BARS = 32
LOOP = BARS * 4 * BEAT
N = int(round(LOOP * SR))
RNG = np.random.default_rng(1977)

# D minor progression, one chord per 2 bars: i - VI - III - VII ... and a darker turn for the last 8 bars
PROG = ["Dm", "Bb", "F", "C", "Dm", "Bb", "Gm", "A", "Dm", "Bb", "F", "C", "Gm", "Eb", "A", "A"]
CHORDS = {  # MIDI notes, root position around the 3rd octave
    "Dm": [50, 53, 57], "Bb": [46, 50, 53], "F": [41, 45, 48], "C": [48, 52, 55],
    "Gm": [43, 46, 50], "A": [45, 49, 52], "Eb": [51, 55, 58],
}


def hz(midi):
    return 440.0 * 2.0 ** ((midi - 69) / 12.0)


def t_axis(seconds):
    return np.arange(int(seconds * SR)) / SR


def place(buf, clip, start_s, gain=1.0):
    """Adds clip at start_s, wrapping round the loop end."""
    i = int(start_s * SR) % N
    n = clip.shape[1]
    end = i + n
    if end <= N:
        buf[:, i:end] += clip * gain
    else:
        first = N - i
        buf[:, i:] += clip[:, :first] * gain
        rest = clip[:, first:]
        while rest.shape[1] > 0:
            k = min(N, rest.shape[1])
            buf[:, :k] += rest[:, :k] * gain
            rest = rest[:, k:]


def stereo(mono, pan=0.0):
    left = np.cos((pan + 1) * np.pi / 4)
    right = np.sin((pan + 1) * np.pi / 4)
    return np.vstack([mono * left, mono * right])


def lowpass(x, cutoff, order=2):
    b, a = signal.butter(order, min(cutoff, SR * 0.45) / (SR / 2), "low")
    return signal.lfilter(b, a, x)


def highpass(x, cutoff, order=2):
    b, a = signal.butter(order, cutoff / (SR / 2), "high")
    return signal.lfilter(b, a, x)


def saw(f, t, detune=0.0):
    ph = (f * (1 + detune)) * t
    return 2.0 * (ph - np.floor(ph + 0.5))


def adsr(n, a, d, s, r):
    env = np.ones(n) * s
    na, nd, nr = int(a * SR), int(d * SR), int(r * SR)
    na = min(na, n)
    env[:na] = np.linspace(0, 1, na, endpoint=False)
    nd = min(nd, max(0, n - na))
    env[na:na + nd] = np.linspace(1, s, nd, endpoint=False)
    if nr > 0 and nr < n:
        env[-nr:] *= np.linspace(1, 0, nr)
    return env


# ---------------------------------------------------------------- instruments

def pad(notes, seconds, cutoff=900.0, detune=0.006):
    t = t_axis(seconds)
    x = np.zeros_like(t)
    for m in notes:
        f = hz(m)
        x += saw(f, t, -detune) + saw(f, t, detune) + 0.5 * saw(f / 2, t)
    x = lowpass(x / (2.5 * len(notes)), cutoff, 2)
    return x * adsr(len(t), seconds * 0.35, 0.1, 1.0, seconds * 0.35)


def pluck(midi, seconds=2.5, bright=3000.0):
    t = t_axis(seconds)
    f = hz(midi)
    x = np.sin(2 * np.pi * f * t) + 0.35 * np.sin(4 * np.pi * f * t) + 0.12 * np.sin(6 * np.pi * f * t)
    x *= np.exp(-t / 0.9)
    return lowpass(x, bright) * adsr(len(t), 0.004, 0.0, 1.0, 0.05)


def string_note(midi, seconds, tremolo=0.0, cutoff=2600.0):
    t = t_axis(seconds)
    f = hz(midi) * (1 + 0.003 * np.sin(2 * np.pi * 5.2 * t))  # vibrato
    ph = np.cumsum(f) / SR
    x = 2.0 * (ph - np.floor(ph + 0.5))
    x = lowpass(x, cutoff, 2)
    if tremolo > 0:
        x *= 0.6 + 0.4 * np.sin(2 * np.pi * tremolo * t)
    return x * adsr(len(t), min(0.25, seconds * 0.3), 0.1, 0.9, min(0.3, seconds * 0.3))


def kick(seconds=0.5):
    t = t_axis(seconds)
    f = 45 + 90 * np.exp(-t / 0.04)
    return np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / 0.18) + 0.3 * np.exp(-t / 0.005) * RNG.uniform(-1, 1, len(t))


def snare(seconds=0.35):
    t = t_axis(seconds)
    noise = highpass(RNG.uniform(-1, 1, len(t)), 1200) * np.exp(-t / 0.09)
    body = np.sin(2 * np.pi * 190 * t) * np.exp(-t / 0.05)
    return 0.8 * noise + 0.5 * body


def tom(midi, seconds=0.6):
    t = t_axis(seconds)
    f = hz(midi) * (1 + 0.5 * np.exp(-t / 0.03))
    return np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / 0.25)


def hat(seconds=0.08):
    t = t_axis(seconds)
    return highpass(RNG.uniform(-1, 1, len(t)), 7000, 4) * np.exp(-t / 0.02)


def brass(notes, seconds, cutoff_peak=2600.0):
    t = t_axis(seconds)
    x = np.zeros_like(t)
    for m in notes:
        x += saw(hz(m), t, 0.004) + saw(hz(m), t, -0.004)
    # filter sweep for a "blat" attack: chunks with a falling cutoff
    out = np.zeros_like(x)
    chunk = 512
    for i in range(0, len(x), chunk):
        c = 400 + cutoff_peak * np.exp(-(i / SR) / 0.25)
        out[i:i + chunk] = lowpass(x[max(0, i - 2048):i + chunk], c)[-len(x[i:i + chunk]):]
    return out / (2 * len(notes)) * adsr(len(t), 0.02, 0.2, 0.7, 0.2)


def choir(notes, seconds):
    # formant-filtered saws on an "ah": two band-passes at ~700 Hz and ~1150 Hz
    t = t_axis(seconds)
    x = np.zeros_like(t)
    for m in notes:
        x += saw(hz(m), t, 0.003) + saw(hz(m), t, -0.005)
    b1, a1 = signal.butter(2, [600 / (SR / 2), 850 / (SR / 2)], "band")
    b2, a2 = signal.butter(2, [1000 / (SR / 2), 1300 / (SR / 2)], "band")
    y = signal.lfilter(b1, a1, x) + 0.6 * signal.lfilter(b2, a2, x)
    return y / len(notes) * adsr(len(t), seconds * 0.3, 0.1, 1.0, seconds * 0.3)


# ---------------------------------------------------------------- stems

def chord_at(bar):
    return CHORDS[PROG[(bar // 2) % len(PROG)]]


def stem_ambient():
    buf = np.zeros((2, N))
    for bar in range(0, BARS, 2):
        c = chord_at(bar)
        place(buf, stereo(pad([m - 12 for m in c], 2 * 4 * BEAT + 2.0, cutoff=700), 0.0), bar * 4 * BEAT, 0.55)
    # wind: slow filtered noise
    wind = lowpass(RNG.uniform(-1, 1, N), 500, 2) * (0.5 + 0.5 * np.sin(2 * np.pi * np.arange(N) / N * 3))
    buf += stereo(wind, -0.2) * 0.12
    # sparse piano-like plucks from the chord, every other bar
    for bar in range(0, BARS, 2):
        c = chord_at(bar)
        for k, beat in enumerate((0, 1.5, 3)):
            if RNG.random() < 0.7:
                place(buf, stereo(pluck(c[k % 3] + 12), RNG.uniform(-0.5, 0.5)), (bar * 4 + beat) * BEAT, 0.25)
    return buf


def stem_tension():
    buf = np.zeros((2, N))
    eighth = BEAT / 2
    for bar in range(BARS):
        root = chord_at(bar)[0] - 12
        for e in range(8):
            accent = 1.0 if e % 4 == 0 else 0.6
            place(buf, stereo(string_note(root, eighth * 0.9, cutoff=1400), -0.3), (bar * 4 * BEAT) + e * eighth, 0.22 * accent)
        # ticking clock on the off-beats
        for q in range(4):
            place(buf, stereo(hat(0.05), 0.4), (bar * 4 + q + 0.5) * BEAT, 0.12)
    # high dissonant cluster swelling every 8 bars
    for bar in range(0, BARS, 8):
        cluster = string_note(86, 8 * BEAT, tremolo=7.0) + string_note(87, 8 * BEAT, tremolo=6.3)
        place(buf, stereo(cluster, 0.3), bar * 4 * BEAT, 0.09)
    return buf


def stem_combat():
    buf = np.zeros((2, N))
    sixteenth = BEAT / 4
    for bar in range(BARS):
        t0 = bar * 4 * BEAT
        for q in range(4):
            place(buf, stereo(kick()), t0 + q * BEAT, 0.55 if q % 2 == 0 else 0.4)
        place(buf, stereo(snare(), 0.1), t0 + BEAT, 0.35)
        place(buf, stereo(snare(), 0.1), t0 + 3 * BEAT, 0.35)
        for s in range(16):
            place(buf, stereo(hat(), 0.5), t0 + s * sixteenth, 0.06 if s % 2 else 0.1)
        root = chord_at(bar)[0] - 24
        for s in range(16):
            note = root + (12 if s in (6, 14) else 0)
            place(buf, stereo(string_note(note, sixteenth * 0.8, cutoff=900), -0.2), t0 + s * sixteenth, 0.2)
        if bar % 2 == 0:
            place(buf, stereo(brass(chord_at(bar), 1.2), 0.2), t0, 0.35)
        if bar % 4 == 3:
            for k, m in enumerate((45, 43, 40, 38)):
                place(buf, stereo(tom(m), -0.4 + 0.25 * k), t0 + (3 + k * 0.25) * BEAT, 0.35)
    return buf


def stem_boss():
    buf = stem_combat() * 0.9
    for bar in range(0, BARS, 2):
        c = chord_at(bar)
        place(buf, stereo(choir([m + 12 for m in c], 2 * 4 * BEAT + 1.0), 0.0), bar * 4 * BEAT, 0.3)
        place(buf, stereo(brass([m - 12 for m in c], 2.0, 1800), -0.1), bar * 4 * BEAT, 0.3)
    for bar in range(BARS):
        place(buf, stereo(tom(33, 0.9)), bar * 4 * BEAT, 0.45)  # a big low hit every bar
    return buf


# ---------------------------------------------------------------- stingers

def sting_alarm():
    n = int(3.0 * SR)
    t = np.arange(n) / SR
    riser = highpass(RNG.uniform(-1, 1, n), 2000) * (t / 3.0) ** 2 * 0.3
    hit = np.zeros(n)
    stab = brass([50, 51, 56, 57], 2.0, 3200)
    hit[int(1.0 * SR):int(1.0 * SR) + len(stab)] += stab * 1.2
    boom = kick(1.5) * 1.2
    hit[int(1.0 * SR):int(1.0 * SR) + len(boom)] += boom
    return stereo(riser + hit)


def sting_hunter():
    n = int(3.5 * SR)
    t = np.arange(n) / SR
    boom = np.zeros(n)
    k = kick(2.5) * 1.4
    boom[:len(k)] += k
    screech = np.sin(2 * np.pi * (1800 + 600 * np.sin(2 * np.pi * 9 * t)) * t) * np.exp(-t / 0.9) * 0.15
    low = lowpass(saw(36.7, t) + saw(37.1, t), 300) * np.exp(-t / 1.2) * 0.6
    return stereo(boom + screech + low)


def sting_resolve():
    seconds = 4.0
    return stereo(pad([50, 54, 57, 62], seconds, cutoff=1600, detune=0.004) * 0.9 + 0.3 * pluck(74, seconds))


# ---------------------------------------------------------------- output

def normalise(x, peak=0.89, rms_target=0.12):
    rms = np.sqrt(np.mean(x ** 2)) + 1e-9
    x = x * (rms_target / rms)
    p = np.max(np.abs(x))
    if p > peak:
        x = np.tanh(x / p * 1.2) / np.tanh(1.2) * peak  # gentle soft clip instead of a hard limiter
    return x


def write(path, x):
    x = np.clip(x, -1.0, 1.0)
    data = (x.T * 32000).astype(np.int16)
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(data.tobytes())
    print("wrote %s (%.1f s)" % (path, x.shape[1] / SR))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "Saved/KochGenerated/Music"
    os.makedirs(out, exist_ok=True)
    stems = {"S_Music_Ambient": stem_ambient, "S_Music_Tension": stem_tension, "S_Music_Combat": stem_combat,
             "S_Music_Boss": stem_boss}
    for name, make in stems.items():
        write(os.path.join(out, name + ".wav"), normalise(make()))
    stings = {"S_Sting_Alarm": sting_alarm, "S_Sting_Hunter": sting_hunter, "S_Sting_Resolve": sting_resolve}
    for name, make in stings.items():
        write(os.path.join(out, name + ".wav"), normalise(make(), rms_target=0.15))


if __name__ == "__main__":
    main()
