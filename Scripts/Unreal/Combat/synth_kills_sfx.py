"""Synthesizes the combat-feel sounds we have no CC0 recording for (plain Python 3, stdlib only; not an editor script).

Writes 48 kHz mono 16-bit WAVs to C:/Dev/KOCH-ASSETS/kills/audio (or argv[1]); setup_kills.py imports them.
  heartbeat_loop      one seamless 70 bpm lub-dub (looped by the engine, pitch raised at low health)
  tinnitus            3 s ear ringing after a close blast (two close sines beating, fading)
  spray_hiss_loop     seamless pressurised-can hiss
  spray_empty         click of an empty can
  knife_swish_01..03  blade through air (band-passed noise sweeping up)
  cough_01..04        male cough placeholders (formant-filtered bursts) until the team records voices
Run: uv run --no-project python Scripts/Unreal/Combat/synth_kills_sfx.py
Filters are textbook RBJ biquads (Audio EQ Cookbook, R. Bristow-Johnson).
"""
import math
import os
import random
import struct
import sys
import wave

RATE = 48000


def write_wav(path, samples, peak=0.89):
    top = max(1e-9, max(abs(s) for s in samples))
    scale = peak / top
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s * scale)) * 32767)) for s in samples))


class Biquad:
    """RBJ biquad; set() may be called per sample for sweeps."""

    def __init__(self):
        self.x1 = self.x2 = self.y1 = self.y2 = 0.0
        self.b0 = self.b1 = self.b2 = self.a1 = self.a2 = 0.0

    def set(self, kind, freq, q):
        w0 = 2.0 * math.pi * min(freq, RATE * 0.45) / RATE
        alpha = math.sin(w0) / (2.0 * q)
        c = math.cos(w0)
        if kind == "lp":
            b0, b1, b2 = (1 - c) / 2, 1 - c, (1 - c) / 2
        elif kind == "hp":
            b0, b1, b2 = (1 + c) / 2, -(1 + c), (1 + c) / 2
        else:  # band-pass, constant 0 dB peak
            b0, b1, b2 = alpha, 0.0, -alpha
        a0, a1, a2 = 1 + alpha, -2 * c, 1 - alpha
        self.b0, self.b1, self.b2, self.a1, self.a2 = b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0
        return self

    def __call__(self, x):
        y = self.b0 * x + self.b1 * self.x1 + self.b2 * self.x2 - self.a1 * self.y1 - self.a2 * self.y2
        self.x2, self.x1, self.y2, self.y1 = self.x1, x, self.y1, y
        return y


def crossfade_loop(samples, fade):
    """Makes a seamless loop: the last `fade` samples are blended into the first ones and dropped."""
    body = samples[:-fade]
    tail = samples[-fade:]
    for i in range(fade):
        t = i / fade
        body[i] = body[i] * t + tail[i] * (1.0 - t)
    return body


def thump(t, f0, f1, decay):
    """Pitch-dropping sine with a fast attack: one heart sound."""
    if t < 0:
        return 0.0
    freq = f1 + (f0 - f1) * math.exp(-t * 30.0)
    phase = 2 * math.pi * (f1 * t + (f0 - f1) * (1 - math.exp(-t * 30.0)) / 30.0)
    env = (1 - math.exp(-t * 400.0)) * math.exp(-t / decay)
    return math.sin(phase) * env + 0.0 * freq


def heartbeat():
    period = 60.0 / 70.0
    n = int(period * RATE)
    lp = Biquad().set("lp", 180.0, 0.7)
    out = []
    for i in range(n + 2400):
        t = (i % n) / RATE
        s = thump(t, 75, 42, 0.09) + 0.7 * thump(t - 0.27, 85, 50, 0.07)
        out.append(lp(s))
    # first 50 ms is the filter settling; the loop wraps cleanly because the tail is silent
    return out[2400:2400 + n]


def tinnitus():
    n = int(3.0 * RATE)
    rng = random.Random(3)
    hp = Biquad().set("hp", 3000.0, 0.7)
    out = []
    for i in range(n):
        t = i / RATE
        env = (1 - math.exp(-t * 60.0)) * math.exp(-t * 0.9)
        tone = math.sin(2 * math.pi * 4200.0 * t) + 0.6 * math.sin(2 * math.pi * 4237.0 * t)
        out.append(env * (0.5 * tone + 0.04 * hp(rng.uniform(-1, 1))))
    return out


def spray_hiss():
    n = int(1.4 * RATE)
    rng = random.Random(7)
    hp, lp, lp2 = Biquad().set("hp", 1800.0, 0.7), Biquad().set("lp", 9000.0, 0.7), Biquad().set("lp", 9000.0, 0.7)
    out = []
    for i in range(n):
        t = i / RATE
        flutter = 0.85 + 0.15 * math.sin(2 * math.pi * 13.0 * t) * math.sin(2 * math.pi * 3.1 * t)
        out.append(lp2(lp(hp(rng.uniform(-1, 1)))) * flutter)
    return crossfade_loop(out[4800:], int(0.25 * RATE))


def spray_empty():
    n = int(0.25 * RATE)
    rng = random.Random(11)
    bp = Biquad().set("bp", 3500.0, 4.0)
    out = []
    for i in range(n):
        t = i / RATE
        click = math.exp(-t * 900.0) + 0.5 * math.exp(-max(0.0, t - 0.06) * 700.0) * (t > 0.06)
        out.append(bp(rng.uniform(-1, 1)) * click * 3.0)
    return out


def swish(seed, length, f0, f1):
    n = int(length * RATE)
    rng = random.Random(seed)
    bp = Biquad()
    out = []
    for i in range(n):
        a = i / n
        bp.set("bp", f0 * (f1 / f0) ** a, 1.6)
        env = math.sin(math.pi * a) ** 2 * (1 - 0.4 * a)
        out.append(bp(rng.uniform(-1, 1)) * env)
    return out


def cough(seed, bursts):
    """One to three cough bursts: a hard glottal onset, then a breathy 'uh' through two formants."""
    rng = random.Random(seed)
    out = []
    for b in range(bursts):
        length = rng.uniform(0.22, 0.32)
        n = int(length * RATE)
        f1, f2 = Biquad().set("bp", rng.uniform(520, 680), 3.0), Biquad().set("bp", rng.uniform(1050, 1300), 4.0)
        lp = Biquad().set("lp", 4200.0, 0.7)
        pitch = rng.uniform(105, 130)
        phase = 0.0
        for i in range(n):
            t = i / RATE
            env = (1 - math.exp(-t * 350.0)) * math.exp(-t * rng.uniform(9.0, 11.0))
            phase += 2 * math.pi * pitch * (1 - 0.3 * t / length) / RATE
            voice = (1.0 if math.sin(phase) > 0.6 else -0.15) * max(0.0, 1 - t * 8.0)
            breath = rng.uniform(-1, 1)
            src = 0.55 * breath + 0.45 * voice
            out.append(lp(1.3 * f1(src) + 0.8 * f2(src) + 0.15 * breath) * env)
        out.extend([0.0] * int(rng.uniform(0.08, 0.16) * RATE))
    return out


def main():
    dest = sys.argv[1] if len(sys.argv) > 1 else "C:/Dev/KOCH-ASSETS/kills/audio"
    os.makedirs(dest, exist_ok=True)
    jobs = {
        "heartbeat_loop": heartbeat(),
        "tinnitus": tinnitus(),
        "spray_hiss_loop": spray_hiss(),
        "spray_empty": spray_empty(),
        "knife_swish_01": swish(21, 0.20, 700, 3200),
        "knife_swish_02": swish(22, 0.24, 600, 2800),
        "knife_swish_03": swish(23, 0.18, 800, 3600),
        "cough_01": cough(31, 2),
        "cough_02": cough(32, 1),
        "cough_03": cough(33, 3),
        "cough_04": cough(34, 2),
    }
    for name, samples in jobs.items():
        path = os.path.join(dest, name + ".wav")
        write_wav(path, samples, 0.6 if name == "tinnitus" else 0.89)
        print(f"{path}  {len(samples) / RATE:.2f} s")


if __name__ == "__main__":
    main()
