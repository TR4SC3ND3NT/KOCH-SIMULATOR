# Blender 5.2 batch (R3 gore): procedural gore meshes for dismemberment, exported as FBX for Scripts/Unreal/Combat/setup_gore.py.
#   SM_Gore_Chunk_01..04  torn meat, 7-14 cm long and flat (slot Flesh)
#   SM_Gore_Bone_01..02   bone shards, 9-14 cm, a knob at one end and a splintered break at the other (slot Bone)
#   SM_Gore_Stump         stump cap, 10 cm across, normal +Z: torn flesh dome with the bone end in the middle (slots Flesh, Bone)
#   SM_Gore_Guts_01..02   intestine coils, 3.5 cm thick: a lump of loops and a loose, kinked strand (slot Guts)
# Run: "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" -b -P Scripts/Blender/make_gore_meshes.py
# Output: C:/Dev/KOCH-ASSETS/gore/models (outside the repo). Deterministic (fixed seeds). Units: metres (UE imports as cm).
import math
import os
import random

import bmesh
import bpy
from mathutils import Vector, noise

OUT = "C:/Dev/KOCH-ASSETS/gore/models"


def clear():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def material(name):
    return bpy.data.materials.get(name) or bpy.data.materials.new(name)


def finish(obj, name, slots):
    obj.name = name
    obj.data.name = name
    obj.data.materials.clear()
    for slot in slots:
        obj.data.materials.append(material(slot))
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.shade_smooth()
    return obj


def lumpy(bm, scale, strength, seed):
    """Pushes every vertex along its normal by layered noise: torn, uneven meat."""
    offset = Vector((seed * 3.1, seed * 7.7, seed * 1.3))
    for v in bm.verts:
        p = v.co * scale + offset
        n = noise.noise(p) * 0.65 + noise.noise(p * 2.7) * 0.35
        v.co += v.normal * (n * strength)


def export(obj, name):
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    path = os.path.join(OUT, f"{name}.fbx")
    bpy.ops.export_scene.fbx(filepath=path, use_selection=True, object_types={"MESH"}, mesh_smooth_type="FACE",
                             add_leaf_bones=False, bake_anim=False, axis_forward="X", axis_up="Z")
    print(f"make_gore_meshes: {path}")


def chunk(index, seed):
    random.seed(seed)
    bm = bmesh.new()
    bmesh.ops.create_icosphere(bm, subdivisions=3, radius=1.0)
    bm.normal_update()
    lumpy(bm, 2.4, 0.6, seed)
    # torn slabs and strips, not balls: one long side, one flat side
    size = Vector((random.uniform(0.035, 0.07), random.uniform(0.018, 0.035), random.uniform(0.01, 0.022)))
    for v in bm.verts:
        v.co = Vector((v.co.x * size.x, v.co.y * size.y, v.co.z * size.z))
    mesh = bpy.data.meshes.new("chunk")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("chunk", mesh)
    bpy.context.collection.objects.link(obj)
    name = f"SM_Gore_Chunk_{index:02d}"
    export(finish(obj, name, ["Flesh"]), name)


def bone_shard(index, seed, length):
    random.seed(seed)
    bm = bmesh.new()
    # shaft along +X, 12 sides, 8 rings; the far end splintered, the near end swells into a knob
    rings, sides, radius = 8, 12, 0.011
    verts = []
    for r in range(rings + 1):
        t = r / rings
        swell = 1.0 + 0.9 * max(0.0, 0.25 - t) * 4.0
        ring = []
        for s in range(sides):
            a = 2.0 * math.pi * s / sides
            jag = random.uniform(-0.25, 0.35) * length if r == rings else 0.0
            ring.append(bm.verts.new((t * length + jag * (0.6 + 0.4 * math.sin(a * 3.0)), math.cos(a) * radius * swell, math.sin(a) * radius * swell * 0.85)))
        verts.append(ring)
    for r in range(rings):
        for s in range(sides):
            bm.faces.new((verts[r][s], verts[r][(s + 1) % sides], verts[r + 1][(s + 1) % sides], verts[r + 1][s]))
    bm.faces.new(list(reversed(verts[0])))
    bm.faces.new(verts[rings])
    bm.normal_update()
    lumpy(bm, 60.0, 0.0015, seed)
    mesh = bpy.data.meshes.new("bone")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("bone", mesh)
    bpy.context.collection.objects.link(obj)
    name = f"SM_Gore_Bone_{index:02d}"
    export(finish(obj, name, ["Bone"]), name)


def stump():
    """A flattened dome of torn flesh (radius 5 cm, 2.2 cm high) on +Z, with the bone end standing out of its middle."""
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=16, radius=1.0)
    for v in list(bm.verts):
        if v.co.z < -0.05:
            bm.verts.remove(v)
    for v in bm.verts:
        v.co = Vector((v.co.x * 0.05, v.co.y * 0.05, max(v.co.z, 0.0) * 0.022))
    bm.normal_update()
    lumpy(bm, 70.0, 0.004, 11)
    for f in bm.faces:
        f.material_index = 0
    # bone: a short cylinder, 1.2 cm radius, 1.5 cm proud of the flesh
    ret = bmesh.ops.create_cone(bm, cap_ends=True, segments=12, radius1=0.012, radius2=0.011, depth=0.03)
    for v in ret["verts"]:
        v.co.z += 0.022
    mesh = bpy.data.meshes.new("stump")
    bm.to_mesh(mesh)
    bm.free()
    # the bone: every face of the cylinder (inside 1.3 cm of the axis, above the base of the dome)
    for poly in mesh.polygons:
        c = poly.center
        poly.material_index = 1 if (c.x * c.x + c.y * c.y) < 0.013 ** 2 and c.z > 0.008 else 0
    obj = bpy.data.objects.new("stump", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(material("Flesh"))
    obj.data.materials.append(material("Bone"))
    obj.name = obj.data.name = "SM_Gore_Stump"
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.shade_smooth()
    export(obj, "SM_Gore_Stump")


def guts(index, seed, length, coil):
    """A tube along a wandering path: coil 1 packs the loops into a lump, coil 0 lets the strand hang loose."""
    random.seed(seed)
    points, step = [], 0.025
    if coil:
        # a tangle: the path wanders over a ball of loops (radius 5-9 cm), turning a little at every step
        u, d = Vector((1.0, 0.0, 0.0)), Vector((0.0, 1.0, 0.0))
        for i in range(int(length / step)):
            radius = 0.07 + 0.02 * math.sin(i * 0.37) * coil
            points.append(u * radius)
            d = (d + Vector((random.uniform(-1, 1), random.uniform(-1, 1), random.uniform(-1, 1))) * 0.45).normalized()
            d = (d - u * d.dot(u)).normalized()
            u = (u + d * (step / radius)).normalized()
    else:
        p, d = Vector((0.0, 0.0, 0.0)), Vector((1.0, 0.0, 0.0))
        for i in range(int(length / step)):
            points.append(p.copy())
            d = (d + Vector((random.uniform(-1, 1), random.uniform(-1, 1), random.uniform(-0.6, 0.6))) * 0.45).normalized()
            p = p + d * step
    curve = bpy.data.curves.new("guts", type="CURVE")
    curve.dimensions = "3D"
    curve.bevel_depth = 0.0175
    curve.bevel_resolution = 3
    spline = curve.splines.new("NURBS")
    spline.points.add(len(points) - 1)
    for sp, q in zip(spline.points, points):
        sp.co = (q.x, q.y, q.z, 1.0)
    spline.use_endpoint_u = True
    spline.order_u = 4
    spline.resolution_u = 3
    obj = bpy.data.objects.new("guts", curve)
    bpy.context.collection.objects.link(obj)
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target="MESH")
    obj = bpy.context.view_layer.objects.active
    # sausage bulges along the tube
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.normal_update()
    lumpy(bm, 45.0, 0.004, seed)
    bm.to_mesh(obj.data)
    bm.free()
    # centre it
    centre = sum((v.co for v in obj.data.vertices), Vector()) / max(len(obj.data.vertices), 1)
    for v in obj.data.vertices:
        v.co -= centre
    name = f"SM_Gore_Guts_{index:02d}"
    export(finish(obj, name, ["Guts"]), name)


def main():
    os.makedirs(OUT, exist_ok=True)
    for i, seed in enumerate((3, 17, 29, 41), start=1):
        clear()
        chunk(i, seed)
    for i, (seed, length) in enumerate(((5, 0.14), (9, 0.09)), start=1):
        clear()
        bone_shard(i, seed, length)
    clear()
    stump()
    clear()
    guts(1, 23, 1.6, 1.0)
    clear()
    guts(2, 31, 0.4, 0.0)
    print("make_gore_meshes: done")


main()
