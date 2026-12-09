# Muzzle flash and smoke sprites for UKochMuzzleFxComponent (R3 weapons). Offline, numpy + Pillow, fully procedural.
# T_MuzzleFlash_01..04: front-on flash, 256 px RGBA: a white-hot core, an orange body and 4-7 thin uneven petals,
#   every one different (real flashes never repeat). Alpha = brightness; the material is additive.
# T_MuzzleSmoke: a soft, lumpy grey puff with feathered alpha for the wisp after a burst.
# Imported by setup_player_weapons.py. Run:
#   uv run --no-project --python 3.12 --with numpy --with pillow python Scripts/Unreal/weapons/make_gun_fx_textures.py <out dir>
import os
import sys

import numpy as np
from PIL import Image

SIZE = 256
RNG = np.random.default_rng(762)


def grid():
    y, x = np.mgrid[0:SIZE, 0:SIZE].astype(np.float64)
    x = (x - SIZE / 2 + 0.5) / (SIZE / 2)
    y = (y - SIZE / 2 + 0.5) / (SIZE / 2)
    return x, y, np.hypot(x, y), np.arctan2(y, x)


def value_noise(scale, octaves=4):
    """Smooth fractal noise in 0..1 (bilinear-upsampled random grids)."""
    out = np.zeros((SIZE, SIZE))
    amp, total = 1.0, 0.0
    for o in range(octaves):
        n = scale * 2 ** o
        g = RNG.random((n + 1, n + 1))
        img = Image.fromarray((g * 255).astype(np.uint8)).resize((SIZE, SIZE), Image.BILINEAR)
        out += amp * np.asarray(img, np.float64) / 255.0
        total += amp
        amp *= 0.5
    return out / total


def flash():
    x, y, r, a = grid()
    petals = RNG.integers(4, 8)
    phase = RNG.uniform(0, 2 * np.pi)
    # each petal its own length and width
    lengths = RNG.uniform(0.6, 1.0, petals)
    widths = RNG.uniform(0.08, 0.2, petals)
    star = np.zeros_like(r)
    for i in range(petals):
        ang = phase + 2 * np.pi * i / petals + RNG.uniform(-0.25, 0.25)
        d = np.angle(np.exp(1j * (a - ang)))
        petal = np.exp(-(d / widths[i]) ** 2) * np.clip(1 - r / lengths[i], 0, 1) ** 1.6
        star = np.maximum(star, petal)
    body = np.exp(-(r / 0.42) ** 2)
    core = np.exp(-(r / 0.1) ** 2)
    breakup = 0.75 + 0.5 * value_noise(6)
    intensity = np.clip((0.8 * star + 0.7 * body) * breakup + 1.2 * core, 0, 1.5)
    # white-hot core, orange body, deeper red-orange at the tips
    rgb = np.stack([np.ones_like(r), 0.45 + 0.5 * np.clip(core + body * 0.6, 0, 1), 0.12 + 0.8 * core], -1)
    alpha = np.clip(intensity, 0, 1)
    img = np.concatenate([rgb * np.clip(intensity, 0, 1)[..., None], alpha[..., None]], -1)
    return Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8), "RGBA")


def smoke():
    x, y, r, a = grid()
    n = value_noise(3, 5)
    shape = np.clip(1 - (r * (0.85 + 0.5 * n)) ** 2, 0, 1) ** 1.5
    alpha = np.clip(shape * (0.6 + 0.6 * value_noise(8, 3)), 0, 1)
    grey = 0.55 + 0.25 * n
    img = np.stack([grey, grey, grey * 0.98, alpha], -1)
    return Image.fromarray((np.clip(img, 0, 1) * 255).astype(np.uint8), "RGBA")


def main(out):
    os.makedirs(out, exist_ok=True)
    for i in range(4):
        flash().save(os.path.join(out, f"T_MuzzleFlash_{i + 1:02d}.png"))
    smoke().save(os.path.join(out, "T_MuzzleSmoke.png"))
    print(f"make_gun_fx_textures: 4 flashes + smoke in {out}")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "C:/Dev/KOCH-ASSETS/weapons/fx")
