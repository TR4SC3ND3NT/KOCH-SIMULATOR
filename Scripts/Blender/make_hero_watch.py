# Blender 5.2 batch script (R4): models the hero's wristwatch, a plain steel dress watch on a dark leather strap (no brand,
# no logo), and exports Art/Hero/SM_Hero_Watch.fbx for Scripts/Unreal/story/setup_hero_true_fp.py.
# Real size in metres (UE imports it in cm): 38 mm case, 18 mm strap around a 58 x 46 mm wrist.
# The strap loops around the X axis (the forearm), the dial faces +Z: UKochHeroAppearance::WatchTransform turns it onto
# the hand_l bone.
# Run: "C:\Program Files\Blender Foundation\Blender 5.2\blender.exe" -b -P Scripts/Blender/make_hero_watch.py
import math
import os

import bpy

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Art", "Hero", "SM_Hero_Watch.fbx")

WRIST_Y = 0.029     # half widths of the wrist ellipse (m)
WRIST_Z = 0.023
STRAP_W = 0.018
STRAP_T = 0.003
CASE_R = 0.019
CASE_H = 0.009


def material(name, rgb, metallic, roughness):
    mat = bpy.data.materials.new(name)
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*rgb, 1.0)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def assign(obj, mat):
    obj.data.materials.clear()
    obj.data.materials.append(mat)


def strap(mat):
    # elliptical band: a ring of quads around X, extruded to the strap thickness
    bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=1.0, depth=STRAP_W, rotation=(0.0, math.radians(90), 0.0))
    band = bpy.context.active_object
    band.name = "Strap"
    bpy.ops.object.transform_apply(rotation=True)  # axis along X before the elliptical scale
    band.scale = (1.0, WRIST_Y + STRAP_T, WRIST_Z + STRAP_T)
    bpy.ops.object.transform_apply(scale=True)
    # hollow it: inner cylinder as a boolean difference
    bpy.ops.mesh.primitive_cylinder_add(vertices=48, radius=1.0, depth=STRAP_W * 1.5, rotation=(0.0, math.radians(90), 0.0))
    inner = bpy.context.active_object
    bpy.ops.object.transform_apply(rotation=True)
    inner.scale = (1.0, WRIST_Y, WRIST_Z)
    bpy.ops.object.transform_apply(scale=True)
    mod = band.modifiers.new("Hollow", "BOOLEAN")
    mod.operation = "DIFFERENCE"
    mod.object = inner
    bpy.context.view_layer.objects.active = band
    bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.data.objects.remove(inner, do_unlink=True)
    assign(band, mat)
    return band


def case(steel, dial):
    top = WRIST_Z + STRAP_T
    parts = []
    bpy.ops.mesh.primitive_cylinder_add(vertices=64, radius=CASE_R, depth=CASE_H, location=(0.0, 0.0, top + CASE_H * 0.5))
    body = bpy.context.active_object
    body.name = "Case"
    bev = body.modifiers.new("Bevel", "BEVEL")
    bev.width = 0.0012
    bev.segments = 3
    bpy.ops.object.modifier_apply(modifier=bev.name)
    assign(body, steel)
    parts.append(body)

    bpy.ops.mesh.primitive_cylinder_add(vertices=64, radius=CASE_R * 0.86, depth=0.0004, location=(0.0, 0.0, top + CASE_H + 0.0002))
    face = bpy.context.active_object
    face.name = "Dial"
    assign(face, dial)
    parts.append(face)

    # two hands and a crown, so it reads as a watch at a glance
    for name, length, angle in (("HourHand", CASE_R * 0.45, 60.0), ("MinuteHand", CASE_R * 0.7, -40.0)):
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, top + CASE_H + 0.0007))
        hand = bpy.context.active_object
        hand.name = name
        hand.scale = (length, 0.0012, 0.0003)
        hand.rotation_euler = (0.0, 0.0, math.radians(angle))
        hand.location.x += math.cos(math.radians(angle)) * length * 0.5
        hand.location.y += math.sin(math.radians(angle)) * length * 0.5
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
        assign(hand, steel)
        parts.append(hand)

    bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=0.0022, depth=0.003, location=(0.0, CASE_R + 0.0012, top + CASE_H * 0.5),
                                        rotation=(math.radians(90), 0.0, 0.0))
    crown = bpy.context.active_object
    crown.name = "Crown"
    assign(crown, steel)
    parts.append(crown)
    return parts


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    steel = material("M_Watch_Steel", (0.72, 0.72, 0.70), 1.0, 0.22)
    leather = material("M_Watch_Strap", (0.035, 0.025, 0.02), 0.0, 0.55)
    dial = material("M_Watch_Dial", (0.86, 0.85, 0.80), 0.0, 0.4)

    objects = [strap(leather)] + case(steel, dial)
    for obj in objects:
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.shade_smooth()
    bpy.ops.object.select_all(action="SELECT")
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.object.join()
    bpy.context.active_object.name = "SM_Hero_Watch"

    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    bpy.ops.export_scene.fbx(filepath=os.path.normpath(OUT), use_selection=False, apply_scale_options="FBX_SCALE_UNITS",
                             mesh_smooth_type="FACE", add_leaf_bones=False)
    print("make_hero_watch:", os.path.normpath(OUT))


main()
