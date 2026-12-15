# UE 5.8 editor script (R2/R4 cinematics): imports the city bus (Art/Vehicles/Bus/koch-bus.glb: Grab3D CC0, recoloured by
# recolor_bus.py) as separate static meshes into /Game/KochSimulator/Environment/Vehicles/Bus and builds
# /Game/KochSimulator/Narrative/Cinematics/BP_Koch_CityBus (AKochCinematicVehicle: body parts + 4 turning wheels).
# The glTF is Y-up with the bus front on +Z; the axis mapping to UE is read from the imported body's bounds, not assumed.
# Idempotent. Run (Output Log, Cmd = Python), not during PIE:  py "<repo>/Scripts/Unreal/story/import_bus.py"
import os

import unreal

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
SRC = os.path.join(REPO, "Art", "Vehicles", "Bus", "koch-bus.glb")
DEST = "/Game/KochSimulator/Environment/Vehicles/Bus"
BP = "/Game/KochSimulator/Narrative/Cinematics/BP_Koch_CityBus"
# glTF node translations (m) of the wheels; every other part sits at (0, 0, -0.171)
WHEELS = {"wheel_fl": (1.02, 0.48, 3.129), "wheel_fr": (-1.02, 0.48, 3.129),
          "wheel_rl": (0.93, 0.48, -2.721), "wheel_rr": (-0.93, 0.48, -2.721)}
PART_OFFSET = (0.0, 0.0, -0.171)
WHEEL_RADIUS = 48.0


def log(msg):
    unreal.log("import_bus: " + msg)


def import_glb():
    task = unreal.AssetImportTask()
    for k, v in (("filename", SRC), ("destination_path", DEST), ("replace_existing", True), ("automated", True),
                 ("save", True)):
        task.set_editor_property(k, v)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    meshes = {}
    for path in unreal.EditorAssetLibrary.list_assets(DEST, recursive=True, include_folder=False):
        asset = unreal.load_asset(path)
        if isinstance(asset, unreal.StaticMesh):
            meshes[asset.get_name()] = asset
    log("imported %d static meshes: %s" % (len(meshes), sorted(meshes)))
    return meshes


def find(meshes, key):
    for name, mesh in meshes.items():
        if key in name.lower():
            return mesh
    return None


def bounds(mesh):
    b = mesh.get_bounding_box()
    return b.min, b.max


def main():
    if not os.path.exists(SRC):
        raise RuntimeError("import_bus: missing " + SRC)
    meshes = import_glb()
    body = find(meshes, "body")
    if body is None:
        raise RuntimeError("import_bus: no body mesh imported")
    lo, hi = bounds(body)
    log("body bounds min %s max %s" % (lo, hi))
    # the longest horizontal extent is the bus's length; its front is the end farther from the centre (+6.39 vs -6.05 m)
    along_x = (hi.x - lo.x) >= (hi.y - lo.y)
    if along_x:
        front_sign = 1.0 if abs(hi.x) > abs(lo.x) else -1.0
    else:
        front_sign = 1.0 if abs(hi.y) > abs(lo.y) else -1.0
    # lateral sign from the door windows (glTF -X side)
    doors = find(meshes, "door")
    lat_sign = 1.0
    if doors:
        dlo, dhi = bounds(doors)
        side = (dlo.y + dhi.y) * 0.5 if along_x else (dlo.x + dhi.x) * 0.5
        lat_sign = -1.0 if side > 0 else 1.0   # glTF x = -1.25 maps to this UE side
    log("length along %s, front %+.0f, glTF +X -> UE %s%s" % ("X" if along_x else "Y", front_sign,
                                                              "+" if lat_sign > 0 else "-", "Y" if along_x else "X"))

    def to_ue(gx, gy, gz):
        fwd, lat, up = gz * 100.0 * front_sign, gx * 100.0 * lat_sign, gy * 100.0
        return unreal.Vector(fwd, lat, up) if along_x else unreal.Vector(lat, fwd, up)

    # the vehicle actor's +X is the front: turn the whole mesh set if the importer laid it along Y
    base_yaw = 0.0 if along_x else (-90.0 if front_sign > 0 else 90.0)
    if along_x and front_sign < 0:
        base_yaw = 180.0
    parts = []
    for name, mesh in meshes.items():
        key = name.lower()
        part = unreal.KochVehiclePart()
        part.set_editor_property("mesh", mesh)
        wheel = next((w for w in WHEELS if w in key), None)
        lo_m, hi_m = bounds(mesh)
        centred = max(abs(lo_m.x + hi_m.x), abs(lo_m.y + hi_m.y), abs(lo_m.z + hi_m.z)) < 5.0
        if wheel and centred:
            pos = to_ue(*WHEELS[wheel])
            part.set_editor_property("b_wheel", True)
        elif wheel:
            pos = unreal.Vector(0.0, 0.0, 0.0)   # the importer baked the node transform: it cannot turn about its hub
            unreal.log_warning("import_bus: %s is not centred on its hub; it will not turn" % name)
        else:
            pos = to_ue(*PART_OFFSET) if centred is False else unreal.Vector(0.0, 0.0, 0.0)
        xf = unreal.Transform(location=pos, rotation=unreal.Rotator(roll=0.0, pitch=0.0, yaw=0.0), scale=unreal.Vector(1, 1, 1))
        part.set_editor_property("transform", xf)
        parts.append(part)

    if not unreal.EditorAssetLibrary.does_asset_exist(BP):
        f = unreal.BlueprintFactory()
        f.set_editor_property("parent_class", unreal.KochCinematicVehicle.static_class())
        folder, name = BP.rsplit("/", 1)
        unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, unreal.Blueprint, f)
    bp = unreal.load_asset(BP)
    cdo = unreal.get_default_object(bp.generated_class())
    cdo.set_editor_property("parts", parts)
    cdo.set_editor_property("wheel_radius", WHEEL_RADIUS)
    del cdo
    unreal.BlueprintEditorLibrary.compile_blueprint(bp)
    unreal.EditorAssetLibrary.save_loaded_asset(bp, False)
    log("%s: %d parts, base yaw %.0f (applied by make_cinematics as an extra yaw)" % (BP, len(parts), base_yaw))
    # make_cinematics reads this back so the keyed path drives the bus front first
    unreal.EditorAssetLibrary.set_metadata_tag(bp, "KochBusYaw", str(base_yaw))
    unreal.EditorAssetLibrary.save_loaded_asset(bp, False)


main()
