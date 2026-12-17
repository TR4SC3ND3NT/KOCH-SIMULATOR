# UE 5.8 editor script (R3 AI): the meat hook and the chain link thrown by AKochMeatHook: both are swept here as OBJ (our own
# geometry, no source model) and imported to /Game/KochSimulator/Characters/Specials/Hook with a worn steel material. Idempotent.
# Run: UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path to this file>
import math
import os
import tempfile

import unreal

ROOT = "/Game/KochSimulator/Characters/Specials/Hook"
MEL = unreal.MaterialEditingLibrary
SIDES = 14


def sweep(points, radii, closed):
    """Tube along points in the XZ plane (cm). Returns vertices, normals and quads of a ring per point."""
    verts, normals, quads, n = [], [], [], len(points)
    for i, (x, z) in enumerate(points):
        a, b = points[(i - 1) % n if closed else max(0, i - 1)], points[(i + 1) % n if closed else min(n - 1, i + 1)]
        tx, tz = b[0] - a[0], b[1] - a[1]
        length = math.hypot(tx, tz) or 1.0
        nx, nz = -tz / length, tx / length
        for s in range(SIDES):
            c, d = math.cos(2 * math.pi * s / SIDES), math.sin(2 * math.pi * s / SIDES)
            normals.append((nx * c, d, nz * c))
            verts.append((x + nx * c * radii[i], d * radii[i], z + nz * c * radii[i]))
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        for s in range(SIDES):
            t = (s + 1) % SIDES
            quads.append((i * SIDES + s, i * SIDES + t, j * SIDES + t, j * SIDES + s))
    return verts, normals, quads


def write_obj(path, parts):
    lines, base = ["o hook"], 1
    for verts, normals, quads in parts:
        lines += ["v %.4f %.4f %.4f" % v for v in verts]
        lines += ["vt %.4f %.4f" % (v[0] * 0.02, v[2] * 0.02) for v in verts]
        lines += ["vn %.4f %.4f %.4f" % v for v in normals]
        for q in quads:
            for tri in ((q[0], q[1], q[2]), (q[0], q[2], q[3])):
                lines.append("f " + " ".join("%d/%d/%d" % ((i + base,) * 3) for i in tri))
        base += len(verts)
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


def hook_parts():
    """Flies along +X: ring at the back, shank, the bend, the point coming back with a barb. About 62 cm long."""
    pts, rad = [], []
    for i in range(9):                                  # shank
        a = i / 8.0
        pts.append((-36.0 + 36.0 * a, 14.0 + 1.5 * math.sin(a * math.pi)))
        rad.append(2.6 + 0.9 * a)
    for i in range(1, 25):                              # bend: three quarters of a turn, thickest at the bottom, to a point
        a = i / 24.0
        ang = math.radians(90.0 - 235.0 * a)
        r = 16.0 - 2.0 * a
        pts.append((r * math.cos(ang), r * math.sin(ang) - 2.0))
        rad.append(max(0.15, (3.5 + 1.2 * math.sin(a * math.pi)) * (1.0 - a ** 3)))
    ring = [(-41.5 + 5.5 * math.cos(2 * math.pi * i / 20), 14.0 + 5.5 * math.sin(2 * math.pi * i / 20)) for i in range(20)]
    tip = pts[-5]
    barb = [(tip[0] + 8.5 * i / 5.0, tip[1] + 1.5 * i / 5.0) for i in range(6)]
    return [sweep(pts, rad, False), sweep(ring, [1.5] * 20, True), sweep(barb, [2.2 * (1.0 - i / 5.0) + 0.1 for i in range(6)], False)]


def link_parts():
    """One chain link along X, 13 x 7.5 cm."""
    pts = []
    for end, start in ((4.0, -90.0), (-4.0, 90.0)):
        pts += [(end + 3.0 * math.cos(math.radians(start + 180.0 * i / 9)), 3.0 * math.sin(math.radians(start + 180.0 * i / 9))) for i in range(10)]
    return [sweep(pts, [0.85] * len(pts), True)]


def usable(mat):
    for usage in ("used_with_instanced_static_meshes", "used_with_nanite"):        # a cooked game can't add them itself: grey steel
        mat.set_editor_property(usage, True)
    MEL.recompile_material(mat)
    unreal.log_warning("setup_meat_hook: steel saved %s" % unreal.EditorAssetLibrary.save_loaded_asset(mat, False))
    return mat


def steel():
    path = ROOT + "/M_MeatHook_Steel"
    if unreal.EditorAssetLibrary.does_asset_exist(path):      # clearing a loaded graph asserts (!IsRooted): delete the asset to redo it
        return usable(unreal.load_asset(path))
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset("M_MeatHook_Steel", ROOT, unreal.Material, unreal.MaterialFactoryNew())
    noise = MEL.create_material_expression(mat, unreal.MaterialExpressionNoise, -700, 0)
    for k, v in dict(scale=0.16, levels=3, output_min=0.0, output_max=1.0).items():
        noise.set_editor_property(k, v)
    local = MEL.create_material_expression(mat, unreal.MaterialExpressionLocalPosition, -900, 0)
    MEL.connect_material_expressions(local, "", noise, "Position")

    def blend(a, b, y, prop):
        mix = MEL.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, y)
        for value, pin, dy in ((a, "A", 0), (b, "B", 80)):
            colour = isinstance(value, tuple)
            c = MEL.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector if colour else unreal.MaterialExpressionConstant, -520, y + dy)
            c.set_editor_property("constant" if colour else "r", unreal.LinearColor(*value) if colour else value)
            MEL.connect_material_expressions(c, "", mix, pin)
        MEL.connect_material_expressions(noise, "", mix, "Alpha")
        MEL.connect_material_property(mix, "", prop)
    blend((0.30, 0.28, 0.26, 1.0), (0.075, 0.028, 0.016, 1.0), 0, unreal.MaterialProperty.MP_BASE_COLOR)       # bare steel to rust and old blood
    blend(0.95, 0.35, 250, unreal.MaterialProperty.MP_METALLIC)
    blend(0.36, 0.72, 500, unreal.MaterialProperty.MP_ROUGHNESS)
    return usable(mat)


def main():
    mat = steel()
    for name, parts in (("SM_MeatHook", hook_parts()), ("SM_ChainLink", link_parts())):
        path = os.path.join(tempfile.gettempdir(), name + ".obj")
        write_obj(path, parts)
        t = unreal.AssetImportTask()
        for k, v in dict(filename=path, destination_path=ROOT, destination_name=name, automated=True, replace_existing=True, save=True).items():
            t.set_editor_property(k, v)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([t])
        mesh = unreal.load_asset(ROOT + "/" + name)
        mesh.set_material(0, mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mesh, False)
        box = mesh.get_bounding_box()
        unreal.log_warning("setup_meat_hook: %s min %s max %s, %d triangles" % (name, box.min, box.max, mesh.get_num_triangles(0)))
    unreal.log_warning("setup_meat_hook: assets %s" % unreal.EditorAssetLibrary.list_assets(ROOT))


main()
