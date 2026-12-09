# Spent 7.62x39 cartridge case for ejected brass, R3 weapons. Blender 5.2, headless.
# True size (CIP drawing, mm): 11.35 rim, extractor groove, 10.07 shoulder at 30.5, 8.6 neck to the 38.7 mouth.
# Long axis Z (mouth up), origin at the centre; other calibres scale it per gun (AShooterWeapon::ShellScale).
# Material slot: Brass. ~400 triangles. Output: <out>/SM_KochCasing_762x39.fbx
# Run: "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" -b -P Scripts/Blender/build_casing.py -- <out dir>
import math
import os
import sys

import bmesh
import bpy

# (radius m, z m) from the base up; the mouth is left open a little to read as a hollow case
PROFILE = [(0.0, 0.0), (0.00560, 0.0), (0.00568, 0.0004), (0.00568, 0.0013), (0.00480, 0.0016), (0.00480, 0.0026),
           (0.00560, 0.0030), (0.00555, 0.0300), (0.00505, 0.0310), (0.00432, 0.0322), (0.00430, 0.0387),
           (0.00380, 0.0387), (0.00380, 0.0340)]


def main(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    us = bpy.context.scene.unit_settings
    us.system, us.scale_length, us.length_unit = "METRIC", 1.0, "METERS"

    mat = bpy.data.materials.new("Brass")
    mat.diffuse_color = (0.78, 0.55, 0.22, 1.0)

    segments = 20
    bm = bmesh.new()
    rings = []
    for r, z in PROFILE:
        rings.append([bm.verts.new((r * math.cos(a), r * math.sin(a), z - 0.0194))
                      for a in (2 * math.pi * i / segments for i in range(segments))])
    for lo, hi in zip(rings, rings[1:]):
        for i in range(segments):
            j = (i + 1) % segments
            bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    bm.faces.new(list(reversed(rings[0])))
    bm.faces.new(rings[-1])   # inner floor of the open mouth
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new("SM_KochCasing_762x39")
    bm.to_mesh(me)
    bm.free()
    me.materials.append(mat)
    ob = bpy.data.objects.new("SM_KochCasing_762x39", me)
    bpy.context.scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.cube_project(cube_size=0.05)
    bpy.ops.object.mode_set(mode="OBJECT")
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(40))

    d = ob.dimensions
    print(f"build_casing: {len(me.polygons)} faces, {d.x * 1000:.1f} x {d.y * 1000:.1f} x {d.z * 1000:.1f} mm")
    bpy.ops.export_scene.fbx(filepath=os.path.join(out_dir, "SM_KochCasing_762x39.fbx"), use_selection=True,
                             object_types={"MESH"}, use_custom_props=False, global_scale=1.0, apply_unit_scale=True,
                             apply_scale_options="FBX_SCALE_NONE", axis_forward="Y", axis_up="Z",
                             bake_space_transform=False, mesh_smooth_type="FACE", use_mesh_modifiers=True,
                             use_tspace=False, use_triangles=True, add_leaf_bones=False, bake_anim=False,
                             path_mode="STRIP", colors_type="NONE")


if __name__ == "__main__":
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    main(argv[0] if argv else "C:/Dev/KOCH-ASSETS/weapons")
