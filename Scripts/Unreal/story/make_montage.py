# Cuts the frames of record_frames.py into the 2-minute story montage: chapter cards out of black, graded 2.39:1 picture,
# slow motion, push-ins, flashes and shakes on the beat, subtitles, titles at the end, the score of make_montage_score.py
# and the game's own sound under the picture when there is a recording.
# The edit is a JSON list (the time line is in bars of the score: 76 BPM, 38 bars = 120 s):
#   {"clips": [{"bar": 3, "bars": 2, "tick": 100, "speed": 1.0, "zoom": [1.0, 1.06], "fx": ["flash","shake"], "pan": [0, 0],
#               "fade_in": s, "fade_out": s, "mood": 0..1}], "cards": [{"bar", "no", "title", "tick"}],
#    "lines": [{"bar", "bars", "who", "text"}], "texts": [...], "credits": bar}
# Run: python3 (numpy, pillow, opencv; ffmpeg on PATH) make_montage.py <frames dir> <edit.json> <score.wav> <out.mp4> [sfx dir]
# "sfx": [[name, bar], ...] lays quiet effects under the score: <sfx dir>/<name>.wav, or "ak" (synthesized shot).
# <frames dir> is the parent when the edit names takes in "src" (one folder per record_*.py run).
#      add --sheet to write three pictures per clip instead (<out>.jpg)
import json
import math
import os
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H, FPS = 1920, 1080, 30
BAR = 4 * 60.0 / 76.0
TOTAL = 38 * BAR
BARS_H = 138                     # letterbox: 1920 x 804
FONTS = os.environ.get("KOCH_FONTS", "/Users/Shared/Epic Games/UE_5.8/Engine/Content/Slate/Fonts")
AMBER, TEXT, DIM = (255, 176, 0), (232, 228, 218), (150, 146, 138)

yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
VIGNETTE = 1.0 - 0.34 * np.clip((((xx - W / 2) / (W * 0.62)) ** 2 + ((yy - H / 2) / (H * 0.62)) ** 2), 0, 1.6)[..., None] ** 1.4
GRAIN = [np.random.default_rng(i).normal(0, 1, (H // 2, W // 2)).astype(np.float32).repeat(2, 0).repeat(2, 1)[..., None] for i in range(6)]
_cache = {}


def font(face, size):
    return ImageFont.truetype(os.path.join(FONTS, "Roboto-%s.ttf" % face), size)


def frame(folder, tick):
    tick = int(tick)
    for d in (0, 1, -1, 2, -2, 3, -3):          # a missing shot: its neighbour
        p = os.path.join(folder, "f_%06d.jpg" % (tick + d))
        if os.path.exists(p):
            if p not in _cache:
                if len(_cache) > 6:
                    _cache.pop(next(iter(_cache)))
                _cache[p] = Image.open(p).convert("RGB")
            return _cache[p]
    return Image.new("RGB", (W, H))


def between(a, b, f):
    """The picture f of the way from a to b, by optical flow (a plain blend ghosts in slow motion); cuts and flashes are not mixed."""
    x, y = np.asarray(a), np.asarray(b)
    small = [cv2.cvtColor(cv2.resize(i, (W // 3, H // 3), interpolation=cv2.INTER_AREA), cv2.COLOR_RGB2GRAY) for i in (x, y)]
    if cv2.absdiff(small[0], small[1]).mean() > 15:      # a cut, a muzzle flash, a whip pan: the flow would smear it
        return a if f < 0.5 else b
    dis = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM)
    fwd = cv2.resize(dis.calc(small[0], small[1], None), (W, H)) * 3.0
    bwd = cv2.resize(dis.calc(small[1], small[0], None), (W, H)) * 3.0
    gx, gy = xx, yy
    m0 = cv2.remap(x, gx - fwd[..., 0] * f, gy - fwd[..., 1] * f, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
    m1 = cv2.remap(y, gx - bwd[..., 0] * (1 - f), gy - bwd[..., 1] * (1 - f), cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
    return Image.fromarray(cv2.addWeighted(m0, 1 - f, m1, f, 0))


def ease(a):
    a = min(1.0, max(0.0, a))
    return a * a * (3 - 2 * a)


def spaced(draw, xy, text, fnt, fill, gap, anchor="mm"):
    """Letter-spaced line centred on xy."""
    widths = [draw.textlength(c, font=fnt) for c in text]
    x = xy[0] - (sum(widths) + gap * (len(text) - 1)) / 2
    for c, w in zip(text, widths):
        draw.text((x, xy[1]), c, font=fnt, fill=fill, anchor="lm")
        x += w + gap


def grade(a, mood):
    """a: float 0..1. Cold shadows, warm lights, less colour; mood 1 = almost drained."""
    lum = (a @ np.array([0.2126, 0.7152, 0.0722], np.float32))[..., None]
    a = lum + (a - lum) * (0.88 - 0.5 * mood)
    a = a * a * (3 - 2 * a) * 0.55 + a * 0.45    # contrast
    shadow = np.clip(1 - lum * 2.2, 0, 1)
    light = np.clip(lum * 1.6 - 0.6, 0, 1)
    a = a + shadow * np.array([-0.018, 0.002, 0.026], np.float32) + light * np.array([0.03, 0.01, -0.03], np.float32)
    return a * (1.06 - 0.14 * mood)


def clip_picture(folder, c, t):
    """t: seconds into the clip."""
    dur = c["bars"] * BAR
    pos = c["tick"] + t * FPS * c.get("speed", 1.0)
    img = frame(folder, pos)
    if c.get("speed", 1.0) < 0.95:
        f = pos - math.floor(pos)
        if f > 0.02:
            img = between(img, frame(folder, pos + 1), f)
    z0, z1 = c.get("zoom", [1.0, 1.05])
    fx = c.get("fx", [])
    z = z0 + (z1 - z0) * (t / dur)
    if "punch" in fx:
        z += 0.10 * math.exp(-t * 9)
    dx = dy = 0.0
    if "shake" in fx:
        k = 14 * math.exp(-t * 4.5)
        dx, dy = k * math.sin(t * 61), k * math.cos(t * 47)
        z = max(z, 1.02)
    px, py = c.get("pan", [0, 0])
    cw, ch = W / z, H / z
    cx = W / 2 + dx + px * (W - cw) / 2 * (2 * t / dur - 1)
    cy = H / 2 + dy + py * (H - ch) / 2
    cx, cy = min(W - cw / 2, max(cw / 2, cx)), min(H - ch / 2, max(ch / 2, cy))
    if z > 1.001:
        img = img.resize((W, H), Image.BICUBIC, box=(cx - cw / 2, cy - ch / 2, cx + cw / 2, cy + ch / 2))
    a = np.asarray(img, np.float32) / 255.0
    if "split" in fx or "flash" in fx:           # colour fringe that settles
        s = int(round(10 * math.exp(-t * 7)))
        if s > 0:
            a = a.copy()
            a[:, s:, 0] = a[:, :-s, 0]
            a[:, :-s, 2] = a[:, s:, 2]
    a = grade(a, c.get("mood", 0.0))
    if "flash" in fx:
        a = a + 0.75 * math.exp(-t * 11)
    k = 1.0
    if c.get("fade_in"):
        k *= ease(t / c["fade_in"])
    if c.get("fade_out"):
        k *= ease((dur - t) / c["fade_out"])
    return a * k


def text_layer(draw_fn, alpha):
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    draw_fn(ImageDraw.Draw(img))
    a = np.asarray(img, np.float32) / 255.0
    return a[..., :3], a[..., 3:] * alpha


def over(a, layer):
    rgb, al = layer
    return a * (1 - al) + rgb * al


def in_out(t, dur, fi=0.5, fo=0.5):
    return ease(t / fi) * ease((dur - t) / fo)


def render(args):
    n, folder, edit = args
    t = n / FPS
    a = np.zeros((H, W, 3), np.float32)
    for c in edit["clips"]:
        t0, dur = c["bar"] * BAR, c["bars"] * BAR
        if t0 <= t < t0 + dur:
            a = clip_picture(os.path.join(folder, c.get("src", "")), c, t - t0)
    for c in edit["cards"]:
        t0 = c["bar"] * BAR
        if t0 <= t < t0 + BAR:
            u = t - t0
            bg = frame(os.path.join(folder, c.get("src", "")), c["tick"]).resize((W // 8, H // 8)).filter(ImageFilter.GaussianBlur(3)).resize((W, H), Image.BICUBIC)
            a = grade(np.asarray(bg, np.float32) / 255.0, 0.8) * 0.20 * in_out(u, BAR, 1.1, 0.7)

            def card(d, u=u, c=c):
                spaced(d, (W / 2, H / 2 - 62), "CHAPTER " + c["no"], font("BoldCondensed", 30), AMBER + (255,), 12)
                spaced(d, (W / 2, H / 2 + 14), c["title"], font("Black", 92), TEXT + (255,), 16 + 5 * u)
                w = 150 * ease(u / 1.2)
                d.rectangle((W / 2 - w, H / 2 + 86, W / 2 + w, H / 2 + 88), fill=AMBER + (255,))
            a = over(a, text_layer(card, in_out(u - 0.15, BAR - 0.15, 0.55, 0.6)))
    for c in edit.get("texts", []):
        t0, dur = c["bar"] * BAR, c["bars"] * BAR
        if t0 <= t < t0 + dur:
            a = over(a, text_layer(lambda d, c=c: spaced(d, (W / 2, H / 2), c["text"], font("Light", 54), TEXT + (255,), 6), in_out(t - t0, dur, 0.9, 0.8)))
    a = a * VIGNETTE
    a = a + GRAIN[n % 6] * 0.014 * (0.35 + a.mean())
    a[:BARS_H] = 0
    a[H - BARS_H:] = 0
    for c in edit.get("lines", []):
        t0, dur = c["bar"] * BAR, c["bars"] * BAR
        if t0 <= t < t0 + dur:
            def sub(d, c=c):
                if c.get("who"):
                    spaced(d, (W / 2, H - 112), c["who"], font("BoldCondensed", 22), AMBER + (255,), 5)
                d.text((W / 2, H - 72), c["text"], font=font("Regular", 34), fill=TEXT + (255,), anchor="mm")
            a = over(a, text_layer(sub, in_out(t - t0, dur, 0.2, 0.25)))
    t0 = edit["credits"] * BAR
    if t >= t0:
        a = credits(a, t - t0)
    return (np.clip(a, 0, 1) * 255).astype(np.uint8).tobytes()


def credits(a, u):
    """Five bars: the title, the team, what it is built with, the last line."""
    def title(d):
        spaced(d, (W / 2, H / 2 - 10), "KOCH", font("Black", 190), TEXT + (255,), 44 + 4 * u)
        d.rectangle((W / 2 - 130, H / 2 + 118, W / 2 + 130, H / 2 + 121), fill=AMBER + (255,))

    def team(d):
        rows = [("TEAM LEADER", "Isa"), ("WORLD AND MAP", "Transcendentalism"), ("CHARACTERS AND ANIMATION", "Azamat"), ("GAMEPLAY AND COMBAT", "Ulukbek"),
                ("NARRATIVE, UI AND INTEGRATION", "Eldiyar")]
        for i, (role, name) in enumerate(rows):
            y = H / 2 - 255 + i * 120
            spaced(d, (W / 2, y), role, font("BoldCondensed", 24), AMBER + (255,), 6)
            d.text((W / 2, y + 43), name, font=font("Light", 48), fill=TEXT + (255,), anchor="mm")

    def built(d):
        spaced(d, (W / 2, 330), "BUILT WITH", font("BoldCondensed", 26), AMBER + (255,), 8)
        rows = ["Unreal Engine 5.8, MetaHuman, Lyra animations  -  Epic Games", "ink  -  inkle      Inkpot  -  The Chinese Room",
                "First Person Rifle Animation  -  xidePunk Studio", "AK-47 model (CC BY-NC 4.0)  -  lokeig",
                "City bus (CC0)  -  Grab3D      Surfaces (CC0)  -  Poly Haven", "Map data  -  OpenStreetMap contributors (ODbL)",
                "Other models, textures and sounds  -  Fab and Quixel creators", "Music  -  synthesized for this film"]
        for i, r in enumerate(rows):
            d.text((W / 2, 400 + i * 52), r, font=font("Regular", 30), fill=DIM + (255,), anchor="mm")

    def last(d):
        d.text((W / 2, H / 2), "The rest of them are next.", font=font("Light", 58), fill=TEXT + (255,), anchor="mm")
    for start, dur, fn in ((0.0, 3.5, title), (3.6, 4.6, team), (8.3, 3.9, built), (12.3, 3.4, last)):
        if start <= u < start + dur:
            a = over(a, text_layer(fn, in_out(u - start, dur, 0.7, 0.7)))
    return a


def effects(edit, folder, out):
    """Writes the quiet effects track: samples and a synthesized rifle shot, with a short room around them."""
    sr, rng = 48000, np.random.default_rng(7)
    buf, bank = np.zeros((int(TOTAL * sr) + sr * 3, 2), np.float32), {}

    def sample(name):
        if name == "ak":
            t = np.arange(int(0.55 * sr)) / sr
            crack = rng.normal(0, 1, len(t)) * np.exp(-t / 0.012)
            body = np.convolve(rng.normal(0, 1, len(t)) * np.exp(-t / 0.09), np.ones(14) / 14, "same") * 1.6
            return 0.5 * (0.55 * crack + body + 1.4 * np.sin(2 * np.pi * (70 * t + 4 * np.exp(-t / 0.03))) * np.exp(-t / 0.06))
        if name not in bank:
            raw = subprocess.run(["ffmpeg", "-loglevel", "error", "-i", os.path.join(folder, name + ".wav"), "-f", "f32le", "-ac", "1", "-ar", str(sr), "-"],
                                 capture_output=True, check=True).stdout
            x = np.frombuffer(raw, np.float32)
            bank[name] = x / max(1e-6, np.abs(x).max()) * 0.7
        return bank[name]
    for name, bar in edit.get("sfx", []):
        x, i = sample(name), int(bar * BAR * sr)
        pan = rng.uniform(-0.25, 0.25)
        for delay, g in ((0.0, 1.0), (0.071, 0.28), (0.163, 0.16), (0.31, 0.08)):
            j = i + int(delay * sr)
            n = min(len(x), len(buf) - j)
            buf[j:j + n, 0] += x[:n] * g * (1 - pan)
            buf[j:j + n, 1] += x[:n] * g * (1 + pan)
    pcm = (np.tanh(buf[:int(TOTAL * sr)]) * 32000).astype(np.int16)
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "s16le", "-ac", "2", "-ar", str(sr), "-i", "-", out], input=pcm.tobytes(), check=True)
    return out


def main():
    argv = [x for x in sys.argv[1:] if not x.startswith("--")]
    folder, edit, score, out = argv[0], json.load(open(argv[1])), argv[2], argv[3]
    game = argv[4] if len(argv) > 4 and os.path.exists(argv[4]) else None
    if "--sheet" in sys.argv:
        tiles = []
        for c in edit["clips"]:
            for part in (0.05, 0.5, 0.95):
                n = int((c["bar"] + c["bars"] * part) * BAR * FPS)
                tiles.append(Image.frombytes("RGB", (W, H), render((n, folder, edit))).resize((480, 270)))
        cols = 6
        sheet = Image.new("RGB", (480 * cols, 270 * math.ceil(len(tiles) / cols)))
        for i, im in enumerate(tiles):
            sheet.paste(im, (480 * (i % cols), 270 * (i // cols)))
        sheet.save(out + ".jpg", quality=85)
        return
    if game:
        game = effects(edit, game, out + ".sfx.wav")
    count = int(round(TOTAL * FPS))
    cmd = ["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % (W, H), "-r", str(FPS), "-i", "-", "-i", score]
    if game:
        cmd += ["-i", game, "-filter_complex", "[2:a]volume=%s[g];[1:a][g]amix=inputs=2:duration=first:normalize=0,alimiter=limit=0.93[a]" % edit.get("game_volume", 0.5),
                "-map", "0:v", "-map", "[a]"]
    cmd += ["-c:v", "libx264", "-preset", "slow", "-crf", "17", "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "256k", "-movflags", "+faststart", "-t", "%.3f" % TOTAL, out]
    pipe = subprocess.Popen(cmd, stdin=subprocess.PIPE)
    with ProcessPoolExecutor(int(os.environ.get("KOCH_JOBS", "7"))) as pool:
        for data in pool.map(render, ((n, folder, edit) for n in range(count)), chunksize=15):
            pipe.stdin.write(data)
    pipe.stdin.close()
    pipe.wait()
    print("montage:", out, "%.1f s" % TOTAL)


if __name__ == "__main__":
    main()
