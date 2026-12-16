# The sad score of the 2-minute story montage (make_montage.py): 38 bars at 76 BPM = exactly 120 s, D minor, synthesized
# from scratch with the toolkit of make_music.py (no samples, no AI music). Bars: 0-1 intro, 2 card I, 3-6 the gate,
# 7 card II, 8-13 the yard and the chief, 14 card III, 15-19 Block C, 20 card IV, 21-25 the giant, 26 card V, 27-29 the garden,
# 30-32 he leaves, 33-37 titles.
# Run: python3 (numpy + scipy) Scripts/Unreal/story/make_montage_score.py <out.wav>
import os
import sys

import numpy as np
from scipy import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_music as mm

SR, BPM, BARS = mm.SR, 76.0, 38
BEAT = 60.0 / BPM
BAR = 4 * BEAT
N = int(round(BARS * BAR * SR))
RNG = np.random.default_rng(38)
CARDS = (2, 7, 14, 20, 26)
PROG = ["Dm", "Bb", "F", "C", "Gm", "Dm", "Eb", "A"]
CH = {"Dm": (38, [50, 57, 62, 65]), "Bb": (34, [46, 53, 58, 62]), "F": (41, [48, 53, 57, 60]), "C": (36, [48, 52, 55, 60]),
      "Gm": (43, [50, 55, 58, 62]), "Eb": (39, [51, 55, 58, 63]), "A": (33, [45, 52, 57, 61])}
# theme, one bar each: (beat, midi, beats)
THEME = [[(0, 69, 3), (3, 65, 1)], [(0, 74, 2), (2, 72, 1), (3, 70, 1)], [(0, 69, 3), (3, 72, 1)], [(0, 67, 4)],
         [(0, 70, 2), (2, 69, 1), (3, 67, 1)], [(0, 69, 2), (2, 65, 2)], [(0, 67, 2), (2, 65, 1), (3, 63, 1)], [(0, 64, 2), (2, 61, 2)]]


def put(buf, mono, at, gain=1.0, pan=0.0):
    i = int(at * SR)
    if i >= N:
        return
    x = mm.stereo(mono, pan)[:, :N - i]
    buf[:, i:i + x.shape[1]] += x * gain


def piano(midi, seconds, vel=1.0):
    t = mm.t_axis(seconds)
    f0, x = mm.hz(midi), np.zeros(int(seconds * SR))
    for k in range(1, 13):
        f = f0 * k * np.sqrt(1 + 0.0004 * k * k)        # stiff strings: slightly sharp partials
        if f > 12000:
            break
        amp = (0.55 + 0.35 * vel) ** (k - 1) / k ** 0.7
        tau = 3.2 * (60.0 / midi) ** 1.5 / (1 + 0.45 * (k - 1))
        x += amp * np.sin(2 * np.pi * f * t + 0.3 * k) * (0.7 * np.exp(-t / tau) + 0.3 * np.exp(-t / (tau * 2.5)))
    knock = RNG.uniform(-1, 1, len(t)) * np.exp(-t / 0.006)
    x += 0.08 * vel * mm.lowpass(knock, 2500)
    return x * mm.adsr(len(t), 0.003, 0.0, 1.0, min(0.4, seconds * 0.4)) * vel * 0.4


def strings(notes, seconds, cutoff=1800.0):
    return sum(mm.string_note(m + d, seconds, cutoff=cutoff) for m in notes for d in (-0.06, 0.05)) / (2 * len(notes))


def boom():
    t = mm.t_axis(3.0)
    f = 34 + 40 * np.exp(-t / 0.09)
    return np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t / 0.8) + 0.25 * mm.lowpass(RNG.uniform(-1, 1, len(t)), 300) * np.exp(-t / 0.4)


def riser(seconds):
    t = mm.t_axis(seconds)
    return mm.highpass(mm.lowpass(RNG.uniform(-1, 1, len(t)), 5000), 500) * (t / seconds) ** 3


def reverb(x, seconds=3.4, wet=0.3):
    t = mm.t_axis(seconds)
    out = np.zeros_like(x)
    for c in range(2):
        ir = mm.lowpass(RNG.normal(0, 1, len(t)), 5500) * np.exp(-t / (seconds / 5.5))
        ir[:int(0.018 * SR)] = 0
        ir /= np.sqrt(np.sum(ir ** 2))
        out[c] = signal.fftconvolve(x[c], ir)[:x.shape[1]]
    return x * (1 - wet * 0.4) + out * wet


def main():
    music, drums = np.zeros((2, N)), np.zeros((2, N))
    for bar in range(BARS):
        at = bar * BAR
        bass, notes = CH[PROG[(bar - 1) % 8] if bar < 30 else (["Dm", "Bb", "F", "C", "Gm", "A", "Dm", "Dm"][bar - 30])]
        theme = THEME[(bar - 1) % 8] if bar < 30 else [THEME[0], THEME[1], THEME[2], THEME[3], THEME[4], THEME[7],
                                                       [(0, 62, 4)], []][bar - 30]
        card = bar in CARDS
        level = 0 if bar < 7 or bar >= 30 else 1 if bar < 14 else 2 if bar < 20 else 3
        # piano: broken chord always; the theme sings from bar 3
        if card:
            put(music, piano(bass + 12, 4.5, 0.7), at, 0.9)
            put(music, piano(bass + 24, 4.5, 0.5), at, 0.7)
            put(drums, boom(), at, 0.9)
        elif bar != 37:
            steps = [0, 1, 2, 3, 2, 1, 2, 1]
            for i, s in enumerate(steps):
                if bar < 2 and i % 2:
                    continue
                put(music, piano(notes[s], 2.6, 0.42 + 0.08 * (i == 0) + RNG.uniform(-0.04, 0.04)), at + i * BEAT / 2 + RNG.uniform(0, 0.012), 0.6, -0.25 + 0.15 * s)
            put(music, piano(bass, 3.6, 0.5), at, 0.6, -0.2)
            if bar >= 3:
                for b, m, d in theme:
                    put(music, piano(m, d * BEAT + 1.8, 0.8), at + b * BEAT, 0.95, 0.15)
                    if level >= 2:
                        put(music, piano(m + 12, d * BEAT + 1.2, 0.6), at + b * BEAT, 0.45, 0.25)
        # strings under the theme, melody doubled when it is heavy
        if 4 <= bar < 33 or bar in (33, 34, 35, 36):
            g = {0: 0.16, 1: 0.26, 2: 0.36, 3: 0.42}[level] * (0.6 if card else 1.0)
            put(music, strings(notes, BAR + 0.5, 1300 + 500 * level), at, g, 0.0)
            put(music, strings([bass, bass + 12], BAR + 0.4, 700), at, g * 0.9, 0.0)
            if not card and (level >= 1 or bar in (30, 31, 32)):
                for b, m, d in theme:
                    put(music, strings([m], d * BEAT + 0.35, 3000), at + b * BEAT, 0.16 + 0.07 * level, 0.35)
        if level >= 1 and not card:      # the chase: a low ostinato and drums that grow
            for i in range(8 if level < 3 else 16):
                step = BEAT / 2 if level < 3 else BEAT / 4
                put(music, mm.string_note(bass + (12 if i % 4 == 2 else 0) + 12, step * 0.8, cutoff=900 + 300 * level), at + i * step, 0.13 + 0.03 * level, -0.35)
            for b in ((0, 2.5) if level == 1 else (0, 1.5, 2.5)):
                put(drums, mm.kick(), at + b * BEAT, 0.42 + 0.06 * level)
            for b in (1, 3) if level >= 2 else (3,):
                put(drums, mm.snare(), at + b * BEAT, 0.16 + 0.05 * level, 0.1)
            for i, b in enumerate((3, 3.33, 3.66) if bar % 2 == 0 else (2, 3.5)):
                put(drums, mm.tom(43 - 3 * i), at + b * BEAT, 0.3 + 0.05 * level, -0.4 + 0.4 * i)
        if level >= 2 and not card:
            put(music, mm.choir([n + 12 for n in notes[:3]], BAR + 0.3), at, 0.32 if level == 2 else 0.42)
        if bar + 1 in CARDS or bar + 1 == 30:   # every chapter ends on a swell into black
            put(music, riser(BEAT * 2), at + BEAT * 2, 0.10)
    last = 36 * BAR                              # the last chord, alone
    for m, g in ((38, 0.8), (50, 0.6), (57, 0.5), (62, 0.6), (65, 0.55)):
        put(music, piano(m, 6.3, 0.6), last, g)
    mix = reverb(music, wet=0.42) + reverb(drums, 2.2, 0.22) * 0.9
    peak = np.max(np.abs(mix))
    mix = np.tanh(mix / peak * 1.25) / np.tanh(1.25) * 0.85   # gentle: the quiet piano must stay quiet
    fade = int(4.0 * SR)
    mix[:, -fade:] *= np.linspace(1, 0, fade) ** 1.5
    mm.write(sys.argv[1], mix)


if __name__ == "__main__":
    main()
