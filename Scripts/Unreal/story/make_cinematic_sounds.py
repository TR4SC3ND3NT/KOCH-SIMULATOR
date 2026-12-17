# Offline generator (R4 audio) for the cutscene sounds the project had no source for: city bus, its door, outdoor air, a
# low hit, a heartbeat. Synthesized with the toolkit of make_music.py (no samples). Imported and placed on the scenes'
# time lines by set_cinematic_sounds.py, which uses the project's own steps, spray, knife, turnstile and voices for the rest.
# Run: python3 (numpy + scipy) Scripts/Unreal/story/make_cinematic_sounds.py <out dir>
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_music as mm

SR = mm.SR
RNG = np.random.default_rng(16)


def noise(n):
    return RNG.uniform(-1, 1, n)


def engine(seconds, rpm, gain):
    """Diesel: firing pulses at rpm(t) with their rattle; gain(t) is the distance."""
    t = mm.t_axis(seconds)
    f = np.interp(t, *zip(*rpm)) / 60.0 * 3.0           # six cylinders, four strokes
    ph = np.cumsum(f) / SR
    x = sum(np.sin(2 * np.pi * ph * k + k) / k ** 0.8 for k in (0.5, 1, 1.5, 2, 3, 4))
    rattle = mm.highpass(mm.lowpass(noise(len(t)), 2600), 500) * (0.4 + 0.6 * np.clip(np.sin(2 * np.pi * ph * 2), 0, 1))
    tyres = mm.lowpass(noise(len(t)), 700) * np.interp(t, *zip(*rpm)) / 1500.0
    return mm.lowpass(x * 0.22 + rattle * 0.22 + tyres * 0.3, 3500) * np.interp(t, *zip(*gain))


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    arrive = engine(7.0, [(0, 1500), (3.5, 1350), (5.6, 800), (7, 620)], [(0, 0.12), (4.5, 0.7), (6, 0.9), (7, 0.55)])
    t = mm.t_axis(7.0)
    brake = np.sin(2 * np.pi * 2350 * t + 3 * np.sin(2 * np.pi * 7 * t)) * np.interp(t, [0, 4.6, 5.3, 5.9, 6.0], [0, 0, 0.05, 0.03, 0])
    leave = engine(8.0, [(0, 620), (1.0, 1500), (3.0, 1100), (4.5, 1600), (8, 1500)], [(0, 0.5), (1.5, 0.85), (4, 0.45), (8, 0.0)])
    idle = engine(5.0, [(0, 620), (5, 620)], [(0, 0.5), (5, 0.5)])
    n = int(1.3 * SR)
    td = np.arange(n) / SR
    door = mm.highpass(noise(n), 1800) * np.interp(td, [0, 0.02, 0.35, 0.5], [0, 0.5, 0.25, 0]) + mm.lowpass(noise(n), 400) * np.exp(-((td - 0.85) / 0.03) ** 2) * 1.6
    n = int(30.0 * SR)
    ta = np.arange(n) / SR
    air = mm.lowpass(noise(n), 420) * (0.22 + 0.10 * np.sin(2 * np.pi * ta / 11.0) + 0.06 * np.sin(2 * np.pi * ta / 4.3))
    for _ in range(26):                                  # a few far birds
        at, f0 = RNG.uniform(0.5, 28.5), RNG.uniform(2600, 4200)
        tb = mm.t_axis(0.16)
        chirp = np.sin(2 * np.pi * (f0 * tb + 900 * np.sin(2 * np.pi * 9 * tb) / 18)) * np.hanning(len(tb)) * RNG.uniform(0.01, 0.035)
        for k in range(RNG.integers(1, 4)):
            i = int((at + k * 0.21) * SR)
            if i + len(chirp) < n:
                air[i:i + len(chirp)] += chirp
    edge = int(1.5 * SR)
    air[:edge] *= np.linspace(0, 1, edge)
    air[-edge:] *= np.linspace(1, 0, edge)
    th = mm.t_axis(3.5)
    hit = np.sin(2 * np.pi * np.cumsum(38 + 60 * np.exp(-th / 0.05)) / SR) * np.exp(-th / 0.7) + 0.5 * mm.lowpass(noise(len(th)), 900) * np.exp(-th / 0.12)
    ts = mm.t_axis(0.7)
    shield = sum(np.sin(2 * np.pi * f * ts) * np.exp(-ts / d) for f, d in ((310, 0.16), (517, 0.11), (843, 0.07), (1390, 0.04))) * 0.35 + mm.lowpass(noise(len(ts)), 1500) * np.exp(-ts / 0.03)
    for name, x, peak in (("A_Cine_BusArrive", arrive + brake, 0.8), ("A_Cine_BusIdle", idle, 0.4), ("A_Cine_BusLeave", leave, 0.7), ("A_Cine_BusDoor", door, 0.6),
                          ("A_Cine_Outdoor", air, 0.3), ("A_Cine_LowHit", hit, 0.9), ("A_Cine_Shield", shield, 0.8)):
        mm.write(os.path.join(out, name + ".wav"), mm.stereo(x / np.max(np.abs(x)) * peak * 1.414))


if __name__ == "__main__":
    main()
