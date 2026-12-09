# Procedural soft guitar case (electric-guitar gig bag) for the hero's back, R3 weapons. Blender 5.2, headless.
# 105 x 36 x 11 cm: padded nylon body with rounded rims, slimmer neck, front pocket, two backpack straps on the back
# side (+X, against the hero), zipper tape around the rim with a metal puller. Long axis Z, origin at the centre.
# Material slots (named for setup_player_weapons.py): Nylon, Webbing, Metal. ~6k triangles, UVs for tiling fabric.
# Output: <out>/SM_KochGuitarCase.fbx (+ a preview render <out>/SM_KochGuitarCase_preview.png).
# Run: "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" -b -P Scripts/Blender/build_guitar_case.py -- <out dir>
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

# half width (m) along the case, bottom (z=-0.525) to top: lower bout, waist, upper bout, neck, headstock pocket
PROFILE = [(-0.525, 0.000), (-0.515, 0.085), (-0.495, 0.135), (-0.46, 0.165), (-0.40, 0.180), (-0.32, 0.176),
           (-0.24, 0.160), (-0.19, 0.150), (-0.13, 0.156), (-0.07, 0.148), (-0.03, 0.120), (0.00, 0.088),
           (0.03, 0.074), (0.20, 0.070), (0.30, 0.071), (0.35, 0.082), (0.41, 0.094), (0.47, 0.091),
           (0.50, 0.074), (0.516, 0.045), (0.525, 0.000)]
BODY_T, NECK_T = 0.11, 0.075   # thickness (m)
RIM_BEVEL, RIM_SEGMENTS = 0.028, 5
SAMPLES = 64                   # outline points per side


def catmull_rom(points, n):
    """n points along a Catmull-Rom spline through points (list of (z, w))."""
    pts = [points[0]] + points + [points[-1]]
    out = []
    for i in range(1, len(pts) - 2):
        p0, p1, p2, p3 = (Vector(p) for p in pts[i - 1:i + 3])
        steps = max(2, n // (len(points) - 1))
        for s in range(steps):
            t = s / steps
            out.append(0.5 * ((2 * p1) + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t
                              + (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t))
    out.append(Vector(points[-1]))
    return [(v.x, max(v.y, 0.0)) for v in out]


def thickness(z):
    u = min(max((z + 0.05) / 0.13, 0.0), 1.0)
    u = u * u * (3 - 2 * u)
    return BODY_T + (NECK_T - BODY_T) * u


def outline():
    """Closed loop (y, z): right side bottom to top, then left side top to bottom (no duplicate tips)."""
    half = catmull_rom(PROFILE, SAMPLES)
    right = [(w, z) for z, w in half]
    left = [(-w, z) for z, w in reversed(half[1:-1])]
    return right + left


def material(name, color, rough, metal=0.0):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = next(n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = rough
    bsdf.inputs["Metallic"].default_value = metal
    return m


def new_object(name, bm, mat):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    me.materials.append(mat)
    return ob


def build_body(nylon):
    loop = outline()
    bm = bmesh.new()
    back = [bm.verts.new((thickness(z) / 2, y, z)) for y, z in loop]
    front = [bm.verts.new((-thickness(z) / 2, y, z)) for y, z in loop]
    n = len(loop)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((front[i], front[j], back[j], back[i]))
    cap_back = bm.faces.new(back)
    cap_front = bm.faces.new(list(reversed(front)))
    bm.normal_update()
    rim = [e for f in (cap_back, cap_front) for e in f.edges]
    bmesh.ops.bevel(bm, geom=rim, offset=RIM_BEVEL, segments=RIM_SEGMENTS, profile=0.5, affect="EDGES", clamp_overlap=True)
    # concave outline (waist): ear clipping keeps the caps inside the outline
    ngons = [f for f in bm.faces if len(f.verts) > 4]
    bmesh.ops.triangulate(bm, faces=ngons, quad_method="BEAUTY", ngon_method="EAR_CLIP")
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return new_object("Body", bm, nylon)


def rounded_box(name, size, center, mat, bevel, rot_x=0.0):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
    bmesh.ops.bevel(bm, geom=bm.edges[:], offset=bevel, segments=3, profile=0.5, affect="EDGES", clamp_overlap=True)
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0), matrix=Matrix.Rotation(rot_x, 3, "X"))
    bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
    return new_object(name, bm, mat)


def zipper(webbing):
    """Tape around the rim a little toward the front face, as on real gig bags."""
    loop = outline()
    curve = bpy.data.curves.new("ZipperCurve", "CURVE")
    curve.dimensions = "3D"
    curve.bevel_depth = 0.0035
    curve.bevel_resolution = 2
    spline = curve.splines.new("POLY")
    spline.points.add(len(loop) - 1)
    for p, (y, z) in zip(spline.points, loop):
        scale = (abs(y) + 0.001) / max(abs(y), 1e-4) if abs(y) > 1e-4 else 1.0
        p.co = (-0.03, y * scale, z + (0.001 if z > 0.5 else -0.001 if z < -0.5 else 0.0), 1.0)
    spline.use_cyclic_u = True
    ob = bpy.data.objects.new("Zipper", curve)
    bpy.context.scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.convert(target="MESH")
    ob = bpy.context.view_layer.objects.active
    ob.data.materials.clear()
    ob.data.materials.append(webbing)
    ob.select_set(False)
    return ob


def main(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    us = bpy.context.scene.unit_settings
    us.system, us.scale_length, us.length_unit = "METRIC", 1.0, "METERS"   # 1 BU = 1 m; FBX export converts to cm

    nylon = material("Nylon", (0.018, 0.018, 0.02), 0.72)
    webbing = material("Webbing", (0.03, 0.03, 0.03), 0.85)
    metal = material("Metal", (0.35, 0.35, 0.36), 0.35, 1.0)

    parts = [build_body(nylon)]
    front_x = -BODY_T / 2
    # front pocket (sheet music / cables), slightly sunk into the padding
    parts.append(rounded_box("Pocket", (0.026, 0.25, 0.21), (front_x - 0.009, 0.0, -0.27), nylon, 0.009))
    # backpack straps on the back side of the body, converging toward the neck (they end where the neck thins)
    for side in (-1, 1):
        parts.append(rounded_box(f"Strap{side}", (0.009, 0.046, 0.37), (BODY_T / 2 + 0.005, side * 0.075, -0.215), webbing,
                                 0.003, rot_x=side * math.radians(8)))
    # carry handle on the side of the body (the case would hang from it)
    parts.append(rounded_box("Handle", (0.03, 0.022, 0.13), (0.0, -0.172, -0.22), webbing, 0.008))
    parts.append(zipper(webbing))
    # zipper pullers where the two sliders meet at the top of the body
    parts.append(rounded_box("Puller", (0.004, 0.012, 0.032), (-0.034, 0.105, -0.02), metal, 0.0015))
    parts.append(rounded_box("Puller2", (0.004, 0.012, 0.032), (-0.034, 0.118, -0.03), metal, 0.0015))

    # UVs per part for a tiling fabric (1 UV unit = 1 m), then one object
    for ob in parts:
        bpy.context.view_layer.objects.active = ob
        ob.select_set(True)
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.cube_project(cube_size=1.0, correct_aspect=True, scale_to_bounds=False)
        bpy.ops.object.mode_set(mode="OBJECT")
        ob.select_set(False)
    for ob in parts:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    case = bpy.context.view_layer.objects.active
    case.name = case.data.name = "SM_KochGuitarCase"
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(35))

    tris = sum(len(p.vertices) - 2 for p in case.data.polygons)
    dims = case.dimensions
    print(f"build_guitar_case: {tris} triangles, {dims.x * 100:.1f} x {dims.y * 100:.1f} x {dims.z * 100:.1f} cm,"
          f" slots {[m.name for m in case.data.materials]}")

    path = os.path.join(out_dir, "SM_KochGuitarCase.fbx")
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={"MESH"}, use_custom_props=False,
                             global_scale=1.0, apply_unit_scale=True, apply_scale_options="FBX_SCALE_NONE",
                             axis_forward="Y", axis_up="Z", bake_space_transform=False, mesh_smooth_type="FACE",
                             use_mesh_modifiers=True, use_mesh_edges=False, use_tspace=False, use_triangles=True,
                             use_metadata=True, bake_anim=False, add_leaf_bones=False, embed_textures=False,
                             path_mode="STRIP", colors_type="NONE")
    print(f"build_guitar_case: wrote {path}")
    preview(case, os.path.join(out_dir, "SM_KochGuitarCase_preview.png"))


def preview(case, path):
    """Three-quarter view from the pocket side, workbench, for a quick look without Unreal."""
    scene = bpy.context.scene
    cam = bpy.data.objects.new("Cam", bpy.data.cameras.new("Cam"))
    scene.collection.objects.link(cam)
    cam.location = (-1.6, -1.1, 0.35)
    cam.rotation_euler = (Vector((0, 0, 0)) - cam.location).to_track_quat("-Z", "Y").to_euler()
    cam.data.lens = 50
    scene.camera = cam
    try:
        scene.render.engine = "BLENDER_WORKBENCH"
    except TypeError:
        pass
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "MATERIAL"
    scene.render.resolution_x, scene.render.resolution_y = 640, 900
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    main(argv[0] if argv else os.path.join("C:/Dev/KOCH-ASSETS/weapons"))
