# UE 5.8 editor script (owner request 2026-12-15, R1 palette change): KOCH's buildings go from the campus red to a dark
# corporate blue. Re-tints the greybox surface instances made by apply_surface_materials.py (parameters Tint, TintAmount
# on M_SurfacePBR): roofs (corrugated sheet), maroon pilasters and window frames, maroon steel posts, the red brick
# plinths and rock-face blocks. Bricks get full tint so they read blue; the texture still gives brick and plaster detail.
# Re-run it after apply_surface_materials.py, which restores the original palette. Run (Output Log, Cmd = Python):
#   py "<repo>/Scripts/Unreal/recolor_koch_blue.py"
import unreal

ROOT = "/Game/KochSimulator/Greybox/Materials"


def srgb(hex_color):
    """sRGB hex -> linear colour (material tints are linear)."""
    h = hex_color.lstrip("#")
    out = []
    for i in (0, 2, 4):
        c = int(h[i:i + 2], 16) / 255.0
        out.append(c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4)
    return unreal.LinearColor(out[0], out[1], out[2], 1.0)


# instance -> (sRGB colour, TintAmount); slightly different blues so roofs, trims and bricks stay readable apart
RECOLOR = {
    "MI_Sheet_Red": ("#1B2A44", 1.0),          # roofs
    "MI_Paint_Maroon": ("#1F2F4F", 1.0),       # pilasters, window frames
    "MI_Steel_Paint_Maroon": ("#18243C", 1.0), # gallery posts, railings
    "MI_Tile_Brick_Red": ("#24355A", 0.85),    # plinth brick tiles
    "MI_Tile_Brick_Maroon": ("#1E2C4A", 0.9),
    "MI_Block_RockFace_Red": ("#22314F", 0.85),
}


def main():
    mel = unreal.MaterialEditingLibrary
    for name, (hex_color, amount) in RECOLOR.items():
        mi = unreal.load_asset("%s/%s" % (ROOT, name))
        if mi is None:
            unreal.log_warning("recolor_koch_blue: missing " + name)
            continue
        mel.set_material_instance_vector_parameter_value(mi, "Tint", srgb(hex_color))
        mel.set_material_instance_scalar_parameter_value(mi, "TintAmount", amount)
        mel.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi, False)
        unreal.log("recolor_koch_blue: %s -> %s (tint %.2f)" % (name, hex_color, amount))


main()
