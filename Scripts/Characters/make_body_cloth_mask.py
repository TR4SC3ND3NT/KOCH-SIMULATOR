"""Rasterises the MetaHuman body UV layout into an opacity mask: white = skin stays visible (hands), black = hidden under
our outfit (sleeves, cargo pants, shoes). Input: JSON {tris: [[uv,uv,uv,[bone,bone,bone]], ...]} exported from the body mesh
in UE (Geometry Script). Usage: python3 make_body_cloth_mask.py <body_uv.json> <out.png> [size]"""
import json
import sys

from PIL import Image, ImageDraw, ImageFilter

VISIBLE_PREFIXES = ("hand_", "thumb_", "index_", "middle_", "ring_", "pinky_", "wrist_outer")


def visible(bone):
    return bone.startswith(VISIBLE_PREFIXES)


def main(src, dst, size=1024):
    tris = json.load(open(src))["tris"]
    img = Image.new("L", (size, size), 0)
    draw = ImageDraw.Draw(img)
    for a, b, c, bones in tris:
        if sum(visible(x) for x in bones) >= 2:  # majority vote per triangle
            draw.polygon([((u % 1.0) * size, v * size) for u, v in (a, b, c)], fill=255)
    img = img.filter(ImageFilter.MaxFilter(5))  # grow the visible islands a few texels: no holes along UV seams
    img.save(dst)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 1024)
