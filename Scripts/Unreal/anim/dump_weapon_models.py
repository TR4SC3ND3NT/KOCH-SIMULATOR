# Headless: dumps every player gun's visible model as triangles in its gameplay mesh's space, with the muzzle socket
# frame, to Saved/WeaponModels/<BP>.json, for drawing landmark sheets (Scripts/Unreal/anim/draw_weapon_sheets.py).
#   UnrealEditor-Cmd.exe KochSimulator.uproject -run=pythonscript -script="<repo>/Scripts/Unreal/anim/dump_weapon_models.py"
import json
import os

import unreal

WEAPONS = ["BP_Rifle_AK_Player", "BP_Pistol_Koch_Player", "BP_SMG_Koch_Player", "BP_Shotgun_Koch_Player", "BP_LMG_Koch_Player"]


def vec(v):
    return [round(v.x, 3), round(v.y, 3), round(v.z, 3)]


def dump(name, out_dir):
    bp = unreal.load_asset("/Game/KochSimulator/Weapons/" + name)
    if not bp:
        unreal.log_warning("dump_weapon_models: missing " + name)
        return
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    actor = actors.spawn_actor_from_class(bp.generated_class(), unreal.Vector(0, 0, 100000))
    try:
        meshes = [c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "Third Person Mesh"]
        if not meshes:
            unreal.log_warning("dump_weapon_models: no third person mesh on " + name)
            return
        gun = meshes[0]
        gun_xf = gun.get_world_transform()
        muzzle_name = actor.get_editor_property("muzzle_socket_name")
        muzzle = gun.get_socket_transform(muzzle_name).make_relative(gun_xf)
        record = {"weapon": name, "muzzle_socket": str(muzzle_name),
                  "muzzle": {"location": vec(muzzle.translation), "forward": vec(muzzle.rotation.get_axis_x()),
                             "up": vec(muzzle.rotation.get_axis_z()), "right": vec(muzzle.rotation.get_axis_y())},
                  "sight_offset": vec(actor.get_editor_property("sight_offset")),
                  "muzzle_socket_offset": vec(actor.get_editor_property("muzzle_socket_offset")),
                  "models": []}
        # the visible model is made at BeginPlay (AShooterWeapon) from ThirdPersonModel / ThirdPersonModelTransform
        sources = [(m.get_editor_property("static_mesh"), m.get_world_transform().make_relative(gun_xf))
                   for m in actor.get_components_by_class(unreal.StaticMeshComponent)
                   if m.get_attach_parent() == gun and m.get_editor_property("static_mesh")]
        if not sources and actor.get_editor_property("third_person_model"):
            sources = [(actor.get_editor_property("third_person_model"), actor.get_editor_property("third_person_model_transform"))]
        for mesh, to_gun in sources:
            verts, tris = [], []
            for section in range(mesh.get_num_sections(0)):
                data = unreal.ProceduralMeshLibrary.get_section_from_static_mesh(mesh, 0, section)
                base = len(verts)
                verts += [vec(to_gun.transform_location(p)) for p in data[0]]
                tris += [base + i for i in data[1]]
            record["models"].append({"mesh": mesh.get_path_name(), "vertices": verts, "triangles": tris})
        with open(os.path.join(out_dir, name + ".json"), "w") as f:
            json.dump(record, f)
        unreal.log("dump_weapon_models: %s, %d models" % (name, len(record["models"])))
    finally:
        actor.destroy_actor()


def main():
    out_dir = os.path.join(unreal.Paths.project_saved_dir(), "WeaponModels")
    os.makedirs(out_dir, exist_ok=True)
    for name in WEAPONS:
        dump(name, out_dir)


main()
