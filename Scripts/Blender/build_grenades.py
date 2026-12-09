# Procedural hand grenades for the player's throwables, R3 weapons. Blender 5.2, headless.
# SM_KochFrag: a ~6.4 cm ovoid steel body (M67-like proportions) with a fuze head, spoon lever and pull ring.
# SM_KochFlashbang: a 4.4 x 11 cm perforated canister with the same fuze. Origin at the centre of mass; Z up.
# Material slots (named for setup_player_weapons.py): Body (frag), FlashBody (flashbang), Metal. A few hundred triangles each;
# no text or markings.
# Output: <out>/SM_KochFrag.fbx, <out>/SM_KochFlashbang.fbx.
# Run: "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" -b -P Scripts/Blender/build_grenades.py -- <out dir>
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector


def material(name, color, rough, metal=0.0):
    m = bpy.data.materials.get(name) or bpy.data.materials.new(name)
    m.diffuse_color = (*color, 1.0)   # viewport / preview colour
    if not m.node_tree:
        m.use_nodes = True
    bsdf = next(n for n in m.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = rough
    bsdf.inputs["Metallic"].default_value = metal
    return m


def to_object(name, bm, mat):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    me.materials.append(mat)
    return ob


def lathe(name, profile, mat, segments=24, z_offset=0.0):
    """Surface of revolution around Z from (radius, z) points, bottom to top, caps closed."""
    bm = bmesh.new()
    rings = []
    for r, z in profile:
        ring = [bm.verts.new((r * math.cos(a), r * math.sin(a), z + z_offset))
                for a in (2 * math.pi * i / segments for i in range(segments))]
        rings.append(ring)
    for lo, hi in zip(rings, rings[1:]):
        for i in range(segments):
            j = (i + 1) % segments
            bm.faces.new((lo[i], lo[j], hi[j], hi[i]))
    bm.faces.new(list(reversed(rings[0])))
    bm.faces.new(rings[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return to_object(name, bm, mat)


def box(name, size, center, mat, rot_y=0.0):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=Vector(size), verts=bm.verts)
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0), matrix=Matrix.Rotation(rot_y, 3, "Y"))
    bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
    return to_object(name, bm, mat)


def ring(name, radius, thickness, center, mat):
    bm = bmesh.new()
    bmesh.ops.create_circle(bm, cap_ends=False, radius=radius, segments=16)
    edges = bm.edges[:]
    geom = bmesh.ops.extrude_edge_only(bm, edges=edges)
    verts = [v for v in geom["geom"] if isinstance(v, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, vec=(0, 0, thickness), verts=verts)
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0), matrix=Matrix.Rotation(math.radians(90), 3, "X"))
    bmesh.ops.translate(bm, vec=Vector(center), verts=bm.verts)
    return to_object(name, bm, mat)


def fuze(prefix, top, metal):
    """Fuze head, spoon lever down the side, pull ring: shared by both grenades. top = z of the body's top (m)."""
    parts = [lathe(f"{prefix}Fuze", [(0.0, 0.0), (0.011, 0.0), (0.011, 0.012), (0.008, 0.02), (0.0, 0.021)], metal, 16, top - 0.002)]
    parts.append(box(f"{prefix}Spoon", (0.004, 0.012, 0.05), (0.016, 0.0, top - 0.012), metal, rot_y=math.radians(-12)))
    parts.append(ring(f"{prefix}Ring", 0.011, 0.002, (-0.014, 0.0, top + 0.012), metal))
    return parts


def build(name, body_parts_fn, out_dir):
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    parts = body_parts_fn()
    for ob in parts:
        bpy.context.view_layer.objects.active = ob
        ob.select_set(True)
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.cube_project(cube_size=0.1, correct_aspect=True, scale_to_bounds=False)
        bpy.ops.object.mode_set(mode="OBJECT")
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    ob = bpy.context.view_layer.objects.active
    ob.name = ob.data.name = name
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(40))
    # origin at the centre of mass, so it tumbles believably
    bpy.ops.object.origin_set(type="ORIGIN_CENTER_OF_VOLUME", center="MEDIAN")
    ob.location = (0.0, 0.0, 0.0)
    tris = sum(len(p.vertices) - 2 for p in ob.data.polygons)
    d = ob.dimensions
    print(f"build_grenades: {name} {tris} triangles, {d.x * 100:.1f} x {d.y * 100:.1f} x {d.z * 100:.1f} cm")
    path = os.path.join(out_dir, f"{name}.fbx")
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={"MESH"}, use_custom_props=False,
                             global_scale=1.0, apply_unit_scale=True, apply_scale_options="FBX_SCALE_NONE",
                             axis_forward="Y", axis_up="Z", bake_space_transform=False, mesh_smooth_type="FACE",
                             use_mesh_modifiers=True, use_mesh_edges=False, use_tspace=False, use_triangles=True,
                             use_metadata=True, bake_anim=False, add_leaf_bones=False, embed_textures=False,
                             path_mode="STRIP", colors_type="NONE")
    return ob


def main(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    us = bpy.context.scene.unit_settings
    us.system, us.scale_length, us.length_unit = "METRIC", 1.0, "METERS"   # 1 BU = 1 m; FBX export converts to cm

    olive = material("Body", (0.07, 0.08, 0.045), 0.6)
    metal = material("Metal", (0.42, 0.42, 0.40), 0.4, 1.0)

    def frag():
        # slightly egg-shaped steel body, 6.4 cm across, flattened shoulder under the fuze
        profile = [(0.0, -0.034)] + [(0.032 * math.sin(math.radians(a)), -0.034 * math.cos(math.radians(a)) * (1.0 if a < 90 else 0.92))
                                     for a in range(15, 166, 15)] + [(0.0105, 0.030)]
        return [lathe("FragBody", profile, olive, 24)] + fuze("Frag", 0.030, metal)

    def flashbang():
        # canister: rolled lip at both ends, a band of vent holes suggested by a narrower waist
        body = lathe("FlashBody", [(0.0, -0.055), (0.020, -0.055), (0.022, -0.052), (0.022, -0.012), (0.0205, -0.008),
                                   (0.0205, 0.008), (0.022, 0.012), (0.022, 0.050), (0.019, 0.053), (0.0, 0.053)],
                     material("FlashBody", (0.06, 0.065, 0.07), 0.45, 0.6), 24)
        return [body] + fuze("Flash", 0.053, metal)

    build("SM_KochFrag", frag, out_dir)
    build("SM_KochFlashbang", flashbang, out_dir)
    print("build_grenades: done")


if __name__ == "__main__":
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    main(argv[0] if argv else "C:/Dev/KOCH-ASSETS/weapons")
