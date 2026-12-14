# Builds the player guns' layered shots, the guitar-case zipper and the throwable sounds (R3 weapons). Offline, numpy only.
# Inputs: field recordings of The Free Firearm Sound Library (Ben Jaszczak, Brian Nelson, Kevin Heras, Matthew Nanney),
# CC0, https://opengameart.org/content/the-free-firearm-sound-library ("Prepared SFX Library": AK-47, Walther PPQ,
# Carl Gustav M45, Nova / Model 12 / CD pump shotguns, Mosin Nagant; near- and mid-distance takes, see GUNS).
# Outputs, 48 kHz 16-bit stereo, into <out>:
#   <Gun>_Close_01..04  near shot cut to the blast and body (outdoor decay removed)
#   <Gun>_TailOut_01..04  mid-distance recording minus its direct crack: the open-air slapback and decay
#   <Gun>_TailIn_01..04  wet-only convolution of the close shot with a synthetic concrete-corridor impulse response
#                        (early reflections + flutter between parallel walls + two-band exponential decay, RT60 ~1 s)
#   Case_Unzip, Case_Zip  procedural zipper (teeth clicks at the pull rate over a friction bed) + fabric flap
#   Case_Open, Case_RifleOut, Case_RifleIn, Case_Close  the first-person guitar-case sequence's foley, timed to its beats
#                        (UKochGuitarCaseComponent: open 0.8 s, pull 0.6 s, stow 0.55 s, close 0.7 s): fabric swing,
#                        strap buckles, zipper, hand into the fabric, the rifle scraping out / in, swishes, a bump.
#                        Only these: ... make_gun_audio.py case <out dir>
#   Frag_Blast, Flash_Bang, Ear_Ringing, Grenade_Bounce_01..03, Grenade_Throw, Shell_Tink_01..03, Hit_Confirm(_Head),
#   Kill_Confirm  synthesized (no recording needed)
# Imported by setup_player_weapons.py. Run:
#   uv run --no-project --python 3.12 --with numpy python Scripts/Unreal/weapons/make_gun_audio.py "<Prepared SFX Library>" <out dir>
import os
import sys
import wave

import numpy as np

RATE = 48000
RNG = np.random.default_rng(1977)

# gun -> near takes, mid takes (folder, file), length of the close layer (s) and when its decay is pulled down (s)
GUNS = {
    "AK": dict(near=[("AK-47", "C_28P"), ("AK-47", "C_29P"), ("AK-47", "C_27P")],
               mid=[("AK-47", "C_31P"), ("AK-47", "C_34P"), ("AK-47", "C_36P")], close=0.32, body=0.09),
    "Pistol": dict(near=[("Walther PPQ", "X_39P")], mid=[("Walther PPQ", "X_31P")], close=0.28, body=0.07),
    "SMG": dict(near=[("Carl Gustav M45", "G_31P"), ("Carl Gustav M45", "G_33P"), ("Carl Gustav M45", "G_35P")],
                mid=[("Carl Gustav M45", "G_20P"), ("Carl Gustav M45", "G_22P"), ("Carl Gustav M45", "G_24P")],
                close=0.26, body=0.07),
    "Shotgun": dict(near=[("Nova", "O_21P"), ("Model 12", "K_22P"), ("CD", "H_21P")],
                    mid=[("Nova", "O_17P"), ("Model 12", "K_17P"), ("CD", "H_16P")], close=0.45, body=0.13),
    # no machine-gun takes in the library: the full-power 7.62x54 Mosin is the closest to a machine gun report
    "LMG": dict(near=[("Mosin Nagant", "M_21P")], mid=[("Mosin Nagant", "M_26P")], close=0.36, body=0.1),
}


# ---------------------------------------------------------------- io

def load(path):
    with wave.open(path, "rb") as w:
        frames, channels, width, rate = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate()
        raw = np.frombuffer(w.readframes(frames), np.uint8)
    if width == 3:
        b = raw.reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        v = np.where(v >= 1 << 23, v - (1 << 24), v) / float(1 << 23)
    elif width == 2:
        v = np.frombuffer(raw.tobytes(), "<i2") / 32768.0
    else:
        raise ValueError(f"{path}: unsupported sample width {width}")
    x = v.reshape(-1, channels).astype(np.float64)
    if channels == 1:
        x = np.repeat(x, 2, 1)
    if rate == 96000:
        x = halve_rate(x)
    elif rate != RATE:
        raise ValueError(f"{path}: {rate} Hz not handled")
    return x


def save(path, x, peak_db=-1.0):
    x = x * (10 ** (peak_db / 20) / max(np.abs(x).max(), 1e-9))
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes((np.clip(x, -1.0, 1.0) * 32767.0).astype("<i2").tobytes())
    print(f"{os.path.basename(path)}: {len(x) / RATE:.2f} s")


def halve_rate(x):
    """96 -> 48 kHz: windowed-sinc low-pass at 0.45 of the new rate, then every other sample."""
    n = np.arange(95) - 47
    k = 0.45 * np.sinc(0.45 * n) * np.hamming(95)
    k /= k.sum()
    return np.stack([np.convolve(x[:, c], k, "same") for c in range(x.shape[1])], 1)[::2]


# ---------------------------------------------------------------- dsp helpers

def biquad(x, kind, freq, q=0.707):
    """RBJ cookbook low/high/band-pass on a mono or stereo signal."""
    w0 = 2 * np.pi * freq / RATE
    alpha, cw = np.sin(w0) / (2 * q), np.cos(w0)
    if kind == "low":
        b = [(1 - cw) / 2, 1 - cw, (1 - cw) / 2]
    elif kind == "high":
        b = [(1 + cw) / 2, -(1 + cw), (1 + cw) / 2]
    else:  # band, 0 dB peak
        b = [alpha, 0.0, -alpha]
    a = [1 + alpha, -2 * cw, 1 - alpha]
    b = [c / a[0] for c in b]
    a1, a2 = a[1] / a[0], a[2] / a[0]
    mono = x.ndim == 1
    x2 = x[:, None] if mono else x
    y = np.zeros_like(x2)
    for c in range(x2.shape[1]):
        s = x2[:, c]
        out = y[:, c]
        x1 = x2_ = y1 = y2 = 0.0
        for i in range(len(s)):
            v = b[0] * s[i] + b[1] * x1 + b[2] * x2_ - a1 * y1 - a2 * y2
            x2_, x1, y2, y1 = x1, s[i], y1, v
            out[i] = v
    return y[:, 0] if mono else y


def fades(x, fade_in, fade_out):
    x = x.copy()
    i, o = int(fade_in * RATE), int(fade_out * RATE)
    if i:
        x[:i] *= np.linspace(0, 1, i)[:, None]
    if o:
        x[-o:] *= np.linspace(1, 0, o)[:, None] ** 2
    return x


def fft_convolve(x, ir):
    n = len(x) + len(ir) - 1
    size = 1 << (n - 1).bit_length()
    return np.fft.irfft(np.fft.rfft(x, size) * np.fft.rfft(ir, size), size)[:n]


def onsets(x, min_gap=0.9):
    """Sample index of each shot with at least min_gap s before the next one (5 ms envelope, 25 % of the peak)."""
    hop = RATE // 200
    env = np.abs(x).max(1)
    env = env[: len(env) // hop * hop].reshape(-1, hop).max(1)
    threshold = 0.25 * env.max()
    starts, last = [], -10 ** 9
    for i, e in enumerate(env):
        if e >= threshold:
            if i - last > 60:
                starts.append(i * hop)
            last = i
    ends = starts[1:] + [len(x)]
    out = []
    for s, e in zip(starts, ends):
        if (e - s) / RATE < min_gap:
            continue
        head = np.abs(x[max(s - RATE // 50, 0): s + RATE // 50]).max(1)
        out.append(max(s - RATE // 50, 0) + int(np.argmax(head >= 0.05 * head.max())))
    return out


# ---------------------------------------------------------------- gun layers

def is_single(shot, window, limit):
    """True if no second round follows within window s (bursts merge into one onset): no 5 ms peak over limit x the first.
    A distant mic hears echoes up to ~0.5 of the direct sound, a second round at ~1.0."""
    hop = RATE // 200
    env = np.abs(shot[: int(window * RATE) // hop * hop]).max(1).reshape(-1, hop).max(1)
    first = env[:10].max()
    return env[14:].max() < limit * first if len(env) > 14 else True


def close_layer(shot, length=0.32, body=0.09):
    """Blast and body: `length` s, the recorded outdoor decay pulled down after `body` s (rifle: 0.32 / 0.09)."""
    n = int(length * RATE)
    c = shot[:n].copy()
    t = np.arange(n) / RATE
    env = np.where(t < body, 1.0, np.exp(-(t - body) / 0.045))
    return fades(c * env[:, None], 0.0005, 0.02)


def tail_out(shot):
    """Mid-distance recording after the direct crack: 1.9 s of slapback and decay, eased in."""
    start = int(0.035 * RATE)
    t = shot[start: start + int(1.9 * RATE)]
    return fades(biquad(t, "high", 90.0), 0.04, 0.35)


def corridor_ir(seconds=1.3, rt60_low=1.05, rt60_high=0.5, width_m=3.2):
    """Stereo IR of a hard concrete corridor: early reflections, flutter between the side walls, two-band decay."""
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    ir = np.zeros((n, 2))
    for ch in range(2):
        # early reflections 4-45 ms (floor, ceiling, near walls), decorrelated per ear
        for _ in range(14):
            d = RNG.uniform(0.004, 0.045)
            ir[int(d * RATE), ch] += RNG.choice([-1, 1]) * RNG.uniform(0.25, 0.7) * (1 - d / 0.06)
        # flutter: the wave bouncing between parallel walls, every width / c seconds
        period = width_m / 343.0
        for k in range(1, 28):
            d = k * period + RNG.uniform(-0.0004, 0.0004)
            if d < seconds:
                ir[int(d * RATE), ch] += 0.55 * (0.82 ** k)
        # diffuse late field: noise split in two bands, the highs absorbed faster
        noise = RNG.standard_normal(n)
        low = biquad(noise, "low", 2500.0)
        high = noise - low
        late = low * np.exp(-6.91 * t / rt60_low) + 0.6 * high * np.exp(-6.91 * t / rt60_high)
        late[: int(0.012 * RATE)] = 0.0
        late[int(0.012 * RATE): int(0.04 * RATE)] *= np.linspace(0, 1, int(0.028 * RATE))
        ir[:, ch] += 0.09 * late
    return ir


def tail_in(close, ir):
    """Wet-only room answer to the close shot; the direct sound stays in the close layer."""
    dry = close[: int(0.16 * RATE)]
    wet = np.stack([fft_convolve(dry[:, c], ir[:, c]) for c in range(2)], 1)[: int(1.5 * RATE)]
    wet = biquad(wet, "high", 120.0)
    return fades(wet, 0.003, 0.3)


# ---------------------------------------------------------------- zipper

def zipper(pulls, seconds, flap_at=None, tick_at=None):
    """pulls: (start s, duration s, teeth per second at start, at end, loudness)."""
    n = int(seconds * RATE)
    out = np.zeros(n)
    click_len = int(0.0016 * RATE)
    click_env = np.exp(-np.arange(click_len) / (0.00035 * RATE))
    for start, dur, r0, r1, gain in pulls:
        t = start
        while t < start + dur:
            u = (t - start) / dur
            rate = r0 + (r1 - r0) * u
            amp = gain * np.sin(np.pi * min(max(u, 0.02), 0.98)) ** 0.5 * RNG.uniform(0.55, 1.0)
            i = int(t * RATE)
            if i + click_len < n:
                out[i: i + click_len] += amp * RNG.standard_normal(click_len) * click_env
            t += (1.0 / rate) * RNG.uniform(0.75, 1.25)
        # friction of the slider on the tape
        i0, i1 = int(start * RATE), min(int((start + dur) * RATE), n)
        bed = RNG.standard_normal(i1 - i0) * 0.12 * gain
        bed *= np.sin(np.linspace(0, np.pi, i1 - i0)) ** 0.7
        out[i0:i1] += bed
    out = biquad(biquad(out, "band", 3200.0, 0.9), "high", 700.0)
    if flap_at is not None:
        # the lid of soft fabric falling open: a dull low thump
        i, m = int(flap_at * RATE), int(0.09 * RATE)
        flap = RNG.standard_normal(m) * np.exp(-np.arange(m) / (0.018 * RATE))
        out[i: i + m] += 0.9 * biquad(flap, "low", 380.0)
    if tick_at is not None:
        # pull tab knocking the slider
        i, m = int(tick_at * RATE), int(0.012 * RATE)
        out[i: i + m] += 0.6 * np.sin(2 * np.pi * 4100 * np.arange(m) / RATE) * np.exp(-np.arange(m) / (0.002 * RATE))
    # a little width: the right ear hears it a fraction later (case behind the right shoulder)
    right = np.concatenate([np.zeros(14), out[:-14]])
    return fades(np.stack([out * 0.9, right], 1), 0.002, 0.05)


def gun_layers(lib, dst, gun, spec, ir):
    """Four close / indoor-tail / outdoor-tail variants of one gun."""
    near, mid = [], []
    for folder, take in spec["near"]:
        x = load(os.path.join(lib, folder, take + ".wav"))
        starts = onsets(x, 0.35)
        singles = [s for s in (x[o: o + RATE] for o in starts) if is_single(s, 0.3, 0.35)]
        near += singles or [x[o: o + RATE] for o in starts[:2]]
    for folder, take in spec["mid"]:
        x = load(os.path.join(lib, folder, take + ".wav"))
        starts = onsets(x, 1.0)
        singles = [s for s in (x[o: o + 2 * RATE] for o in starts) if is_single(s, 0.9, 0.7)]
        mid += singles or [x[o: o + 2 * RATE] for o in starts[:1]]
    print(f"{gun}: {len(near)} near, {len(mid)} mid shots")
    if not near or not mid:
        raise RuntimeError(f"{gun}: no usable shots")

    # the loudest near shots: the cleanest transients
    near.sort(key=lambda s: -np.abs(s[: RATE // 20]).max())
    for i in range(4):
        close = close_layer(near[i % len(near)], spec["close"], spec["body"])
        save(os.path.join(dst, f"{gun}_Close_{i + 1:02d}.wav"), close, -1.0)
        save(os.path.join(dst, f"{gun}_TailIn_{i + 1:02d}.wav"), tail_in(close, ir[i % 2]), -3.0)
        save(os.path.join(dst, f"{gun}_TailOut_{i + 1:02d}.wav"), tail_out(mid[i % len(mid)]), -3.0)


# ---------------------------------------------------------------- throwables (synthesized)

def decay(seconds, tau):
    return np.exp(-np.arange(int(seconds * RATE)) / (tau * RATE))


def stereo(mono, delay=10):
    return np.stack([mono, np.concatenate([np.zeros(delay), mono[:-delay]])], 1)


def frag_blast():
    """Supersonic crack, a body of low-passed noise, a sub thump falling in pitch, then a long rumble with debris."""
    n = int(2.4 * RATE)
    t = np.arange(n) / RATE
    out = np.zeros(n)
    out[: int(0.004 * RATE)] += RNG.standard_normal(int(0.004 * RATE))
    body = biquad(RNG.standard_normal(n), "low", 1800.0) * np.exp(-t / 0.09)
    sub = np.sin(2 * np.pi * np.cumsum(35 + 70 * np.exp(-t / 0.08)) / RATE) * np.exp(-t / 0.35)
    rumble = biquad(RNG.standard_normal(n), "low", 260.0) * np.exp(-t / 0.7) * np.clip(t / 0.05, 0, 1)
    out += 1.2 * body + 1.6 * sub + 2.5 * rumble
    for _ in range(40):   # stones and fragments landing
        i = int(RNG.uniform(0.15, 1.6) * RATE)
        m = int(0.006 * RATE)
        out[i: i + m] += RNG.uniform(0.02, 0.12) * RNG.standard_normal(m) * decay(0.006, 0.0015)
    return fades(stereo(out, 13), 0.0, 0.3)


def flash_bang():
    """A flashbang is mostly one very sharp report: broadband crack, short bright decay, little low end."""
    n = int(1.4 * RATE)
    t = np.arange(n) / RATE
    noise = RNG.standard_normal(n)
    crack = noise * np.exp(-t / 0.012)
    bright = biquad(noise, "high", 1200.0) * np.exp(-t / 0.18)
    thump = biquad(noise, "low", 400.0) * np.exp(-t / 0.06)
    return fades(stereo(1.4 * crack + 0.6 * bright + 0.5 * thump, 9), 0.0, 0.3)


def ear_ringing():
    """Acoustic-trauma tinnitus: two close high tones beating slowly, fading over seconds."""
    n = int(4.5 * RATE)
    t = np.arange(n) / RATE
    tone = np.sin(2 * np.pi * 3800 * t) + 0.6 * np.sin(2 * np.pi * 3806 * t) + 0.25 * np.sin(2 * np.pi * 6150 * t)
    env = np.clip(t / 0.08, 0, 1) * np.exp(-t / 1.6)
    return fades(stereo(tone * env, 3), 0.0, 0.5)


def grenade_bounce():
    """Steel body on hard ground: a few inharmonic partials over a dull knock."""
    n = int(0.2 * RATE)
    t = np.arange(n) / RATE
    ring = sum(a * np.sin(2 * np.pi * f * RNG.uniform(0.97, 1.03) * t) * np.exp(-t / d)
               for f, a, d in ((2150, 0.5, 0.03), (3420, 0.35, 0.02), (5630, 0.25, 0.012)))
    knock = biquad(RNG.standard_normal(n), "low", 700.0) * np.exp(-t / 0.01)
    return fades(stereo(ring + 1.5 * knock, 6), 0.0, 0.03)


def grenade_throw():
    """Pin pulled (spring ring), lever flying off, then the arm swish."""
    n = int(0.6 * RATE)
    t = np.arange(n) / RATE
    out = 0.5 * np.sin(2 * np.pi * 4400 * t) * np.exp(-t / 0.02)
    i = int(0.18 * RATE)
    lever = np.zeros(n)
    lever[i:] = np.sin(2 * np.pi * 2900 * t[: n - i]) * np.exp(-t[: n - i] / 0.012)
    out += 0.4 * lever
    out += 0.9 * biquad(RNG.standard_normal(n), "band", 900.0, 0.7) * np.exp(-((t - 0.38) / 0.08) ** 2)
    return fades(stereo(out, 8), 0.0, 0.05)


def shell_tink():
    """A spent brass case on hard ground: thin bright partials, then a smaller second bounce."""
    n = int(0.35 * RATE)
    t = np.arange(n) / RATE
    out = np.zeros(n)
    for start, gain in ((0.0, 1.0), (RNG.uniform(0.06, 0.12), 0.45), (RNG.uniform(0.16, 0.24), 0.18)):
        i = int(start * RATE)
        tt = t[: n - i]
        ring = sum(a * np.sin(2 * np.pi * f * RNG.uniform(0.96, 1.04) * tt) * np.exp(-tt / d)
                   for f, a, d in ((4700, 0.6, 0.05), (7300, 0.4, 0.03), (9900, 0.25, 0.018)))
        out[i:] += gain * ring
    return fades(stereo(out, 4), 0.0, 0.05)


def hit_confirm(head=False):
    """Felt more than heard: a dull, short knock (body) or a crisper, higher tick (head)."""
    n = int(0.12 * RATE)
    t = np.arange(n) / RATE
    click = biquad(RNG.standard_normal(n), "band", 2600.0 if head else 1300.0, 1.2) * np.exp(-t / 0.004)
    tone = np.sin(2 * np.pi * (1900.0 if head else 190.0) * t) * np.exp(-t / (0.02 if head else 0.035))
    return fades(stereo(1.2 * click + (0.5 if head else 0.9) * tone, 2), 0.0, 0.02)


def kill_confirm():
    """The kill: a low, short thump under a soft click, distinct from the hit tick but not a game-show chime."""
    n = int(0.25 * RATE)
    t = np.arange(n) / RATE
    thump = np.sin(2 * np.pi * np.cumsum(55 + 60 * np.exp(-t / 0.03)) / RATE) * np.exp(-t / 0.07)
    click = biquad(RNG.standard_normal(n), "band", 1800.0, 1.0) * np.exp(-t / 0.005)
    return fades(stereo(1.3 * thump + 0.6 * click, 2), 0.0, 0.04)


def fabric_rustle(n, start, dur, gain, grains=40):
    """Nylon rustle: short high crinkle grains scattered over [start, start + dur] s."""
    out = np.zeros(n)
    for _ in range(grains):
        i = int((start + RNG.uniform(0.0, dur)) * RATE)
        m = int(RNG.uniform(0.004, 0.022) * RATE)
        if i + m < n:
            out[i: i + m] += RNG.uniform(0.3, 1.0) * RNG.standard_normal(m) * np.exp(-np.arange(m) / (0.004 * RATE))
    return gain * biquad(biquad(out, "band", 3800.0, 0.8), "high", 1200.0)


def swish(n, center, width, freq, gain):
    """Air moved by something swung past: band noise under a bell envelope (center, width in s)."""
    t = np.arange(n) / RATE
    return gain * biquad(RNG.standard_normal(n), "band", freq, 0.7) * np.exp(-((t - center) / width) ** 2)


def bump(n, at, gain, freq=140.0):
    """A dull soft hit (the case landing in the hands, the rifle bottoming in it)."""
    out = np.zeros(n)
    i, m = int(at * RATE), int(0.1 * RATE)
    m = min(m, n - i)
    out[i: i + m] = RNG.standard_normal(m) * np.exp(-np.arange(m) / (0.02 * RATE))
    return gain * biquad(out, "low", freq)


def ring(n, at, freq, gain, tau):
    """A small metal part knocked: a decaying tone."""
    out = np.zeros(n)
    i = int(at * RATE)
    t = np.arange(n - i) / RATE
    out[i:] = np.sin(2 * np.pi * freq * t) * np.exp(-t / tau)
    return gain * out


def scrape(n, start, dur, gain):
    """The rifle sliding against the nylon and the zipper teeth: stick-slip friction (band noise, jittered
    amplitude) swelling over [start, start + dur] s, with a few teeth catching the metal."""
    t = np.arange(n) / RATE
    u = np.clip((t - start) / dur, 0.0, 1.0)
    window = np.where((t >= start) & (t <= start + dur), np.sin(np.pi * u) ** 0.6, 0.0)
    jitter = np.repeat(RNG.uniform(0.35, 1.0, n // 480 + 1), 480)[:n]   # 10 ms stick-slip steps
    out = biquad(RNG.standard_normal(n), "band", 1700.0, 1.2) * jitter * window
    for _ in range(6):
        out += ring(n, start + RNG.uniform(0.1, 0.9) * dur, RNG.uniform(2400, 3600), 0.25, 0.004)
    return gain * out


def case_sequence(dst):
    """The four foley parts of the first-person guitar-case sequence, each timed to its beats (see the header)."""
    os.makedirs(dst, exist_ok=True)
    n = int(0.85 * RATE)
    swing = swish(n, 0.11, 0.07, 600.0, 0.8) + fabric_rustle(n, 0.0, 0.25, 0.6) + bump(n, 0.24, 0.5)
    swing += ring(n, 0.07, 3200.0, 0.3, 0.01) + ring(n, 0.16, 4600.0, 0.25, 0.008)   # strap buckles
    swing += fabric_rustle(n, 0.64, 0.16, 0.45, 25)                                  # the hand into the top
    opened = stereo(swing, 12)
    opened[: int(0.85 * RATE)] += 2.2 * zipper([(0.27, 0.35, 150, 270, 1.0)], 0.85)
    save(os.path.join(dst, "Case_Open.wav"), fades(opened, 0.002, 0.05), -4.0)

    n = int(0.6 * RATE)
    out = scrape(n, 0.0, 0.2, 0.9) + ring(n, 0.2, 2600.0, 0.5, 0.03) + swish(n, 0.3, 0.09, 900.0, 0.7)
    out += fabric_rustle(n, 0.0, 0.15, 0.3, 20)
    save(os.path.join(dst, "Case_RifleOut.wav"), fades(stereo(out, 10), 0.002, 0.05), -5.0)

    n = int(0.55 * RATE)
    out = swish(n, 0.12, 0.08, 800.0, 0.6) + scrape(n, 0.3, 0.22, 0.85) + bump(n, 0.52, 0.7, 120.0)
    save(os.path.join(dst, "Case_RifleIn.wav"), fades(stereo(out, 10), 0.002, 0.03), -5.0)

    n = int(0.7 * RATE)
    out = swish(n, 0.58, 0.08, 600.0, 0.7) + fabric_rustle(n, 0.5, 0.2, 0.5) + ring(n, 0.6, 3400.0, 0.3, 0.01)
    closed = stereo(out, 12) + 2.2 * zipper([(0.13, 0.34, 220, 330, 1.0)], 0.7, tick_at=0.47)
    save(os.path.join(dst, "Case_Close.wav"), fades(closed, 0.002, 0.05), -4.0)


def main(lib, dst):
    os.makedirs(dst, exist_ok=True)
    ir = [corridor_ir() for _ in range(2)]
    for gun, spec in GUNS.items():
        gun_layers(lib, dst, gun, spec, ir)

    # unzip: a long pull round the body of the case, a short one up the neck, the lid falls open
    save(os.path.join(dst, "Case_Unzip.wav"), zipper([(0.03, 0.46, 140, 260, 1.0), (0.58, 0.18, 220, 300, 0.8)], 0.9, flap_at=0.78), -4.0)
    # zip: one quick continuous pull, the tab knocks at the end
    save(os.path.join(dst, "Case_Zip.wav"), zipper([(0.02, 0.5, 200, 330, 1.0)], 0.7, tick_at=0.54), -4.0)

    save(os.path.join(dst, "Frag_Blast.wav"), frag_blast(), -0.5)
    save(os.path.join(dst, "Flash_Bang.wav"), flash_bang(), -0.5)
    save(os.path.join(dst, "Ear_Ringing.wav"), ear_ringing(), -12.0)
    for i in range(3):
        save(os.path.join(dst, f"Grenade_Bounce_{i + 1:02d}.wav"), grenade_bounce(), -6.0)
    save(os.path.join(dst, "Grenade_Throw.wav"), grenade_throw(), -8.0)

    for i in range(3):
        save(os.path.join(dst, f"Shell_Tink_{i + 1:02d}.wav"), shell_tink(), -10.0)
    save(os.path.join(dst, "Hit_Confirm.wav"), hit_confirm(False), -10.0)
    save(os.path.join(dst, "Hit_Confirm_Head.wav"), hit_confirm(True), -10.0)
    save(os.path.join(dst, "Kill_Confirm.wav"), kill_confirm(), -8.0)


if __name__ == "__main__":
    if sys.argv[1] == "case":
        case_sequence(sys.argv[2])
    else:
        main(sys.argv[1], sys.argv[2])
