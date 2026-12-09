"""Synthesizes the combat-feel sounds we have no CC0 recording for (plain Python 3, stdlib only; not an editor script).

Writes 48 kHz mono 16-bit WAVs to C:/Dev/KOCH-ASSETS/kills/audio (or argv[1]); setup_kills.py imports them.
  heartbeat_loop      one seamless 70 bpm lub-dub (looped by the engine, pitch raised at low health)
  tinnitus            3 s ear ringing after a close blast (two close sines beating, fading)
  spray_hiss_loop     seamless pressurised-can hiss
  spray_empty         click of an empty can
  knife_swish_01..03  blade through air (band-passed noise sweeping up)
  cough_01..04        male cough placeholders (formant-filtered bursts) until the team records voices
  voice_*             pain / scream / death / choke / dying breath / call for help / surrender placeholders (formant synthesis)
  impact_<surface>_*  bullet impacts: concrete, metal (ping, some ricochets), wood, dirt, glass, flesh
  headshot_crunch     bone crack and wet slap; bodyfall_heavy: body, limbs and kit hitting the floor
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

# ---------------------------------------------------------------- voice placeholders (formant synthesis)
# Source-filter model: a Rosenberg glottal pulse train (with jitter and shimmer) plus breath noise, through three formant
# band-passes (Klatt-style, vowel formants from Peterson & Barney 1952, adult male). Crude next to a real voice, but it
# carries pitch, effort and breath, which is what a pain line needs from 20 m away. To be replaced by recordings.

VOWELS = {"a": (730, 1090, 2440), "o": (570, 840, 2410), "u": (300, 870, 2240), "e": (530, 1840, 2480), "uh": (640, 1190, 2390)}


def lerp3(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def voice(seed, length, pitch, vowel, amp, breath, rough=0.3, attack_noise=0.0):
    """pitch/vowel/amp/breath: functions of t in [0, 1] (Hz, (F1, F2, F3), 0..1, 0..1). Returns samples."""
    rng = random.Random(seed)
    n = int(length * RATE)
    formants = [Biquad(), Biquad(), Biquad()]
    gains = (1.0, 0.55, 0.28)
    out = []
    phase = 0.0
    period_jitter = 1.0
    shimmer = 1.0
    prev_flow = 0.0
    for i in range(n):
        t = i / n
        if i % 240 == 0:  # formants move slowly: refresh every 5 ms
            for f, freq in zip(formants, vowel(t)):
                f.set("bp", freq, max(freq / 90.0, 1.5))
        phase += pitch(t) * period_jitter / RATE
        if phase >= 1.0:
            phase -= 1.0
            period_jitter = 1.0 + rough * rng.gauss(0.0, 0.025)
            shimmer = 1.0 + rough * rng.gauss(0.0, 0.12)
        # Rosenberg glottal flow; its derivative stands in for the lip radiation
        if phase < 0.4:
            flow = 0.5 * (1.0 - math.cos(math.pi * phase / 0.4))
        elif phase < 0.56:
            flow = math.cos(0.5 * math.pi * (phase - 0.4) / 0.16)
        else:
            flow = 0.0
        pulse = (flow - prev_flow) * 18.0 * shimmer
        prev_flow = flow
        b = breath(t)
        noise = rng.uniform(-1.0, 1.0)
        source = pulse * (1.0 - b) + noise * b * 0.6
        if attack_noise > 0.0 and t * length < 0.03:
            source += rng.uniform(-1.0, 1.0) * attack_noise
        s = sum(g * f(source) for g, f in zip(gains, formants))
        out.append(s * amp(t))
    return out


def env(attack, release, length):
    """Attack/release in seconds as a 0..1 envelope over t in [0, 1]."""
    a, r = attack / length, release / length
    return lambda t: min(1.0, t / a if a > 0 else 1.0) * min(1.0, (1.0 - t) / r if r > 0 else 1.0)


def pain(seed):
    rng = random.Random(seed)
    length = rng.uniform(0.2, 0.34)
    v = VOWELS[rng.choice(["uh", "a", "u"])]
    p0 = rng.uniform(120, 150)
    return voice(seed, length, lambda t: p0 * (1.15 - 0.35 * t), lambda t: v, env(0.01, 0.12, length),
                 lambda t: 0.25 + 0.3 * t, rough=0.6, attack_noise=0.8)


def pain_heavy(seed):
    rng = random.Random(seed)
    length = rng.uniform(0.85, 1.3)
    top = rng.uniform(330, 420)
    def pitch(t):
        rise = min(1.0, t / 0.2)
        return (200 + (top - 200) * rise) * (1.0 - 0.3 * max(0.0, t - 0.5)) * (1.0 + 0.03 * math.sin(2 * math.pi * 6.0 * t * length))
    return voice(seed, length, pitch, lambda t: lerp3(VOWELS["a"], VOWELS["uh"], t), env(0.03, 0.3, length),
                 lambda t: 0.12 + 0.25 * t, rough=1.0, attack_noise=0.5)


def death(seed):
    rng = random.Random(seed)
    length = rng.uniform(0.6, 1.0)
    p0 = rng.uniform(190, 240)
    return voice(seed, length, lambda t: p0 * (1.0 - 0.5 * t), lambda t: lerp3(VOWELS["a"], VOWELS["o"], t), env(0.02, 0.4, length),
                 lambda t: 0.15 + 0.6 * t, rough=0.8)


def choke(seed):
    """Gurgling: a low voice chopped by random wet bursts."""
    rng = random.Random(seed)
    length = rng.uniform(0.9, 1.4)
    n = int(length * RATE)
    bubbles = [0.0] * n
    pos = 0
    while pos < n:
        width = int(rng.uniform(0.02, 0.05) * RATE)
        for k in range(width):
            if pos + k < n:
                bubbles[pos + k] = math.sin(math.pi * k / width)
        pos += width + int(rng.uniform(0.01, 0.06) * RATE)
    base = voice(seed, length, lambda t: 95 - 20 * t, lambda t: VOWELS["o"], env(0.05, 0.3, length), lambda t: 0.5, rough=1.0)
    return [s * (0.25 + 0.75 * b) for s, b in zip(base, bubbles)]


def dying_breath(seed):
    """A weak wet inhale, then a shaky exhale with a little voice in it."""
    rng = random.Random(seed)
    inhale = rng.uniform(0.45, 0.7)
    exhale = rng.uniform(0.6, 1.1)
    a = voice(seed, inhale, lambda t: 90, lambda t: VOWELS["e"], env(0.15, 0.1, inhale), lambda t: 0.95, rough=0.5)
    gap = [0.0] * int(0.08 * RATE)
    b = voice(seed + 1, exhale, lambda t: 100 - 25 * t, lambda t: VOWELS["uh"], env(0.05, 0.4, exhale), lambda t: 0.7 + 0.25 * t, rough=1.0)
    return [s * 0.5 for s in a] + gap + b


def call_for_help(seed):
    """Two strained syllables, rising: a stand-in for "help me" until it is recorded."""
    rng = random.Random(seed)
    first, second = rng.uniform(0.28, 0.36), rng.uniform(0.45, 0.6)
    p = rng.uniform(170, 200)
    a = voice(seed, first, lambda t: p * (1.0 + 0.1 * t), lambda t: VOWELS["e"], env(0.02, 0.08, first), lambda t: 0.2, rough=0.7, attack_noise=0.6)
    gap = [0.0] * int(0.06 * RATE)
    b = voice(seed + 1, second, lambda t: p * (1.15 + 0.15 * math.sin(math.pi * t)), lambda t: lerp3(VOWELS["e"], VOWELS["a"], t),
              env(0.03, 0.2, second), lambda t: 0.2 + 0.3 * t, rough=0.8)
    return a + gap + b


def surrender(seed):
    """Three quick pleading syllables (stand-in for "don't shoot")."""
    rng = random.Random(seed)
    out = []
    p = rng.uniform(190, 230)
    for k in range(3):
        length = rng.uniform(0.16, 0.24)
        out += voice(seed + k, length, lambda t, k=k: p * (1.05 - 0.15 * t + 0.04 * k), lambda t: VOWELS["o"], env(0.02, 0.08, length),
                     lambda t: 0.3, rough=0.9, attack_noise=0.3)
        out += [0.0] * int(rng.uniform(0.07, 0.12) * RATE)
    return out


VOICE_JOBS = {
    **{f"voice_pain_{i:02d}": (lambda i=i: pain(100 + i)) for i in range(1, 7)},
    **{f"voice_painheavy_{i:02d}": (lambda i=i: pain_heavy(200 + i)) for i in range(1, 5)},
    **{f"voice_death_{i:02d}": (lambda i=i: death(300 + i)) for i in range(1, 4)},
    **{f"voice_choke_{i:02d}": (lambda i=i: choke(400 + i)) for i in range(1, 4)},
    **{f"voice_dyingbreath_{i:02d}": (lambda i=i: dying_breath(500 + i)) for i in range(1, 6)},
    **{f"voice_help_{i:02d}": (lambda i=i: call_for_help(600 + i)) for i in range(1, 4)},
    **{f"voice_surrender_{i:02d}": (lambda i=i: surrender(700 + i)) for i in range(1, 4)},
}

# ---------------------------------------------------------------- bullet impacts, headshot crunch, heavy body fall
# A supersonic round hitting something is a very short broadband crack (< 2 ms), the material's own ring or thud, and the
# debris that follows. Modelled per surface from those three parts; all short, no soft tails ("plastic" = too long, too dull).


def crack(rng, length=0.002, gain=1.0):
    n = int(length * RATE)
    return [rng.uniform(-1.0, 1.0) * gain * (1.0 - i / n) ** 2 for i in range(n)]


def mix(*layers):
    n = max(len(layer) for layer in layers)
    out = [0.0] * n
    for layer in layers:
        for i, s in enumerate(layer):
            out[i] += s
    return out


def noise_burst(rng, length, kind, freq, q, decay, gain=1.0, delay=0.0):
    f = Biquad().set(kind, freq, q)
    pad = int(delay * RATE)
    n = int(length * RATE)
    return [0.0] * pad + [f(rng.uniform(-1.0, 1.0)) * gain * math.exp(-i / RATE / decay) for i in range(n)]


def tone(freq, length, decay, gain=1.0, delay=0.0, drop=0.0):
    pad = int(delay * RATE)
    n = int(length * RATE)
    out = [0.0] * pad
    phase = 0.0
    for i in range(n):
        t = i / RATE
        phase += 2 * math.pi * freq * (1.0 - drop * t / length) / RATE
        out.append(math.sin(phase) * gain * math.exp(-t / decay))
    return out


def patter(rng, length, count, freq, gain):
    """Debris landing: scattered tiny clicks, sparser and quieter over time."""
    n = int(length * RATE)
    out = [0.0] * n
    f = Biquad().set("bp", freq, 2.0)
    for _ in range(count):
        at = int((rng.random() ** 1.7) * (n - 200))
        amp = gain * rng.uniform(0.3, 1.0) * (1.0 - at / n)
        for k in range(int(0.002 * RATE)):
            out[at + k] += rng.uniform(-1.0, 1.0) * amp * (1.0 - k / (0.002 * RATE))
    return [f(s) for s in out]


def impact_concrete(seed):
    rng = random.Random(seed)
    return mix(crack(rng, 0.0015, 1.0),
               noise_burst(rng, 0.09, "bp", rng.uniform(1800, 2600), 1.2, 0.018, 0.9),
               tone(rng.uniform(110, 150), 0.08, 0.02, 0.5),
               patter(rng, 0.35, rng.randint(10, 18), 3500, 0.35))


def impact_metal(seed):
    rng = random.Random(seed)
    base = rng.uniform(1500, 2300)
    rings = [tone(base * ratio, 0.6, rng.uniform(0.08, 0.22), gain) for ratio, gain in ((1.0, 0.5), (1.59, 0.35), (2.41, 0.25), (3.3, 0.15))]
    layers = [crack(rng, 0.001, 1.0), noise_burst(rng, 0.03, "hp", 4000, 0.7, 0.006, 0.6)] + rings
    if rng.random() < 0.4:  # ricochet: the round leaves whining
        layers.append(tone(rng.uniform(3000, 4200), 0.45, 0.25, 0.25, delay=0.01, drop=0.6))
    return mix(*layers)


def impact_wood(seed):
    rng = random.Random(seed)
    return mix(crack(rng, 0.0015, 0.8),
               noise_burst(rng, 0.1, "bp", rng.uniform(500, 800), 3.0, 0.03, 1.0),
               noise_burst(rng, 0.06, "bp", 2400, 1.5, 0.01, 0.4),
               patter(rng, 0.2, rng.randint(4, 8), 2000, 0.25))


def impact_dirt(seed):
    rng = random.Random(seed)
    return mix(tone(rng.uniform(70, 100), 0.12, 0.035, 0.9),
               noise_burst(rng, 0.25, "lp", 900, 0.7, 0.06, 0.8),
               patter(rng, 0.4, rng.randint(14, 24), 1500, 0.3))


def impact_glass(seed):
    rng = random.Random(seed)
    tinkles = [tone(rng.uniform(3500, 8000), 0.25, rng.uniform(0.03, 0.08), rng.uniform(0.08, 0.2), delay=rng.uniform(0.0, 0.4))
               for _ in range(rng.randint(10, 18))]
    return mix(crack(rng, 0.002, 1.0), noise_burst(rng, 0.05, "hp", 3000, 0.7, 0.012, 0.9), *tinkles)


def impact_flesh(seed):
    """Wet, dull and short: a slap through a low resonance and a body thump; no ring at all."""
    rng = random.Random(seed)
    return mix(noise_burst(rng, 0.08, "bp", rng.uniform(280, 420), 2.0, 0.018, 1.0),
               noise_burst(rng, 0.05, "bp", 1400, 1.0, 0.008, 0.35),
               tone(rng.uniform(75, 95), 0.1, 0.03, 0.8))


def headshot_crunch(seed):
    """Bone giving way: a hard dry crack, a crunch of small cracks, then a wet slap."""
    rng = random.Random(seed)
    crunch = patter(rng, 0.06, 14, 2800, 0.9)
    return mix(crack(rng, 0.003, 1.0),
               crunch,
               noise_burst(rng, 0.12, "bp", 350, 2.0, 0.03, 0.9, delay=0.02),
               tone(85, 0.12, 0.04, 0.6, delay=0.015))


def body_fall_heavy(seed):
    """A man and his gear hitting the floor: the body thump, the limbs after it, and the kit rattling."""
    rng = random.Random(seed)
    return mix(tone(rng.uniform(48, 60), 0.3, 0.08, 1.0),
               noise_burst(rng, 0.25, "lp", 400, 0.7, 0.06, 0.6),
               tone(rng.uniform(70, 90), 0.2, 0.05, 0.5, delay=0.13),
               noise_burst(rng, 0.2, "lp", 500, 0.7, 0.05, 0.4, delay=0.13),
               patter(rng, 0.5, 12, 2500, 0.2))


IMPACT_JOBS = {
    **{f"impact_concrete_{i:02d}": (lambda i=i: impact_concrete(800 + i)) for i in range(1, 5)},
    **{f"impact_metal_{i:02d}": (lambda i=i: impact_metal(810 + i)) for i in range(1, 5)},
    **{f"impact_wood_{i:02d}": (lambda i=i: impact_wood(820 + i)) for i in range(1, 5)},
    **{f"impact_dirt_{i:02d}": (lambda i=i: impact_dirt(830 + i)) for i in range(1, 5)},
    **{f"impact_glass_{i:02d}": (lambda i=i: impact_glass(840 + i)) for i in range(1, 5)},
    **{f"impact_flesh_{i:02d}": (lambda i=i: impact_flesh(850 + i)) for i in range(1, 5)},
    "headshot_crunch": lambda: headshot_crunch(860),
    "bodyfall_heavy": lambda: body_fall_heavy(870),
}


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
    jobs.update({name: make() for name, make in VOICE_JOBS.items()})
    jobs.update({name: make() for name, make in IMPACT_JOBS.items()})
    for name, samples in jobs.items():
        path = os.path.join(dest, name + ".wav")
        write_wav(path, samples, 0.6 if name == "tinnitus" else 0.55 if "dyingbreath" in name else 0.89)
        print(f"{path}  {len(samples) / RATE:.2f} s")


if __name__ == "__main__":
    main()
