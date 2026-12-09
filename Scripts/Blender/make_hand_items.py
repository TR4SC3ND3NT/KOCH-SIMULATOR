"""Blender 5.2 batch script: builds the combat knife and the pepper-spray can (our own models, no source assets).

Run: "C:/Program Files/Blender Foundation/Blender 5.2/blender.exe" -b -P Scripts/Blender/make_hand_items.py [-- <out_dir>]
Writes SM_KochKnife.fbx and SM_KochPepperSpray.fbx to C:/Dev/KOCH-ASSETS/kills/models (default).
Conventions for Unreal (Scripts/Unreal/Combat/setup_kills.py imports them): metres in Blender = cm in UE after import;
+X is forward (blade tip / spray nozzle), +Z up, origin at the grip so the item sits in the fist.
Knife: ~23 cm drop-point blade with a ground edge, steel guard, oval rubber handle. Can: 11 cm, 36 mm body, black actuator.
"""
import math
import os
import sys

import bmesh
import bpy


def out_dir():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    return argv[0] if argv else "C:/Dev/KOCH-ASSETS/kills/models"


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.unit_settings.system = "METRIC"
    bpy.context.scene.unit_settings.scale_length = 1.0


def material(name, color, metallic, roughness):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def new_object(name, mesh):
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def blade_mesh(length=0.165):
    """Drop-point blade in the XZ plane: thick flat spine on top, ground edge below, converging at the tip."""
    bm = bmesh.new()
    steps = 28
    rows = []
    for i in range(steps + 1):
        a = i / steps
        x = a * length
        # spine level until 2/3, then drops to the tip; edge straight, then sweeps up (belly)
        spine = 0.0125 if a < 0.66 else 0.0125 - (a - 0.66) / 0.34 * 0.0105
        edge = -0.0145 if a < 0.6 else -0.0145 + ((a - 0.6) / 0.4) ** 1.6 * 0.0165
        thick = 0.0021 * (1.0 - 0.75 * a ** 3)  # half-thickness at the spine
        if i == steps:
            tip = bm.verts.new((x, 0.0, 0.002))
            rows.append((tip, tip, tip, tip))
            continue
        rows.append((
            bm.verts.new((x, thick, spine)), bm.verts.new((x, -thick, spine)),
            bm.verts.new((x, 0.00025, edge)), bm.verts.new((x, -0.00025, edge)),
        ))
    for (sl0, sr0, el0, er0), (sl1, sr1, el1, er1) in zip(rows, rows[1:]):
        for quad in ((sl0, el0, el1, sl1), (sr0, sr1, er1, er0), (sl0, sl1, sr1, sr0), (el0, er0, er1, el1)):
            unique = list(dict.fromkeys(quad))
            if len(unique) >= 3:
                bm.faces.new(unique)
    sl, sr, el, er = rows[0]
    bm.faces.new((sl, sr, er, el))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("Blade")
    bm.to_mesh(mesh)
    bm.free()
    return mesh


def add_box(name, size, location, mat, bevel=0.0):
    mesh = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co = (v.co.x * size[0] + location[0], v.co.y * size[1] + location[1], v.co.z * size[2] + location[2])
    if bevel > 0:
        bmesh.ops.bevel(bm, geom=list(bm.edges), offset=bevel, segments=2, affect="EDGES")
    bm.to_mesh(mesh)
    bm.free()
    obj = new_object(name, mesh)
    obj.data.materials.append(mat)
    return obj


def add_cylinder(name, radius, depth, location, axis, mat, segments=20, squash=(1.0, 1.0)):
    """Cylinder along axis 'X' or 'Z'; squash scales the cross-section (oval handles)."""
    mesh = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=segments, radius1=radius, radius2=radius, depth=depth)
    for v in bm.verts:
        x, y, z = v.co.x * squash[0], v.co.y * squash[1], v.co.z
        if axis == "X":
            x, y, z = z, x, y
        v.co = (x + location[0], y + location[1], z + location[2])
    bm.to_mesh(mesh)
    bm.free()
    obj = new_object(name, mesh)
    obj.data.materials.append(mat)
    for poly in obj.data.polygons:
        poly.use_smooth = True
    return obj


def join_and_export(objects, name, path):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.object.join()
    item = bpy.context.view_layer.objects.active
    item.name = name
    # one UV set for later texturing; the materials are plain PBR values for now
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(66.0), island_margin=0.02)
    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.ops.export_scene.fbx(
        filepath=path, use_selection=True, object_types={"MESH"}, apply_scale_options="FBX_SCALE_UNITS",
        axis_forward="X", axis_up="Z", mesh_smooth_type="FACE", use_mesh_modifiers=True, add_leaf_bones=False,
        bake_anim=False)
    print(f"make_hand_items: wrote {path}")


def make_knife(path):
    reset_scene()
    steel = material("M_KochKnife_Steel", (0.56, 0.57, 0.58), 1.0, 0.28)
    grip = material("M_KochKnife_Grip", (0.025, 0.025, 0.025), 0.0, 0.62)

    handle_length = 0.11
    blade_start = handle_length * 0.5 + 0.008  # origin = middle of the handle (the fist)
    blade = new_object("Blade", blade_mesh())
    blade.location.x = blade_start
    blade.data.materials.append(steel)
    bpy.context.view_layer.objects.active = blade
    bpy.ops.object.select_all(action="DESELECT")
    blade.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    guard = add_box("Guard", (0.008, 0.022, 0.046), (blade_start - 0.004, 0.0, -0.001), steel, bevel=0.0012)
    handle = add_cylinder("Handle", 0.0125, handle_length, (0.0, 0.0, -0.003), "X", grip, 24, squash=(0.82, 1.18))
    pommel = add_cylinder("Pommel", 0.0128, 0.008, (-handle_length * 0.5 - 0.004, 0.0, -0.003), "X", steel, 24, squash=(0.85, 1.2))
    # three finger grooves read as a moulded grip
    rings = [add_cylinder(f"Ring{i}", 0.0131, 0.003, (-0.03 + i * 0.022, 0.0, -0.003), "X", grip, 24, squash=(0.84, 1.2)) for i in range(3)]
    join_and_export([blade, guard, handle, pommel] + rings, "SM_KochKnife", path)


def make_spray(path):
    reset_scene()
    paint = material("M_KochSpray_Can", (0.32, 0.015, 0.01), 0.7, 0.35)
    plastic = material("M_KochSpray_Cap", (0.02, 0.02, 0.02), 0.0, 0.5)

    body = add_cylinder("Body", 0.018, 0.10, (0.0, 0.0, 0.0), "Z", paint, 32)
    shoulder = add_cylinder("Shoulder", 0.0155, 0.008, (0.0, 0.0, 0.054), "Z", paint, 32)
    actuator = add_cylinder("Actuator", 0.012, 0.018, (0.0, 0.0, 0.067), "Z", plastic, 24)
    nozzle = add_cylinder("Nozzle", 0.0028, 0.012, (0.012, 0.0, 0.071), "X", plastic, 12)
    # flip-top safety tab behind the button, the silhouette that says "spray" and not "deodorant"
    tab = add_box("Tab", (0.006, 0.014, 0.01), (-0.011, 0.0, 0.077), plastic, bevel=0.0008)
    base = add_cylinder("Base", 0.0175, 0.004, (0.0, 0.0, -0.051), "Z", plastic, 32)
    join_and_export([body, shoulder, actuator, nozzle, tab, base], "SM_KochPepperSpray", path)


def main():
    dest = out_dir()
    os.makedirs(dest, exist_ok=True)
    make_knife(os.path.join(dest, "SM_KochKnife.fbx"))
    make_spray(os.path.join(dest, "SM_KochPepperSpray.fbx"))


main()
