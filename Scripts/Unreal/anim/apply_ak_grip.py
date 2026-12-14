# Headless (no editor window): writes the AK's first-person grip points into DA_Weapon_AK, the same values
# Scripts/Unreal/weapons/setup_player_weapons.py sets. For the animation loop (Scripts/Unreal/anim/pose_loop.sh).
#   UnrealEditor-Cmd.exe KochSimulator.uproject -run=pythonscript -script="<repo>/Scripts/Unreal/anim/apply_ak_grip.py"
import unreal


def main():
    ak = unreal.load_asset("/Game/KochSimulator/Weapons/Data/DA_Weapon_AK")
    grip = ak.get_editor_property("grip")
    grip.set_editor_property("left_hand", unreal.Transform(location=unreal.Vector(-1.5, 30.0, -2.2)))
    grip.set_editor_property("right_knuckle", unreal.Vector(-2.0, -6.0, -7.0))
    # finger wrap cylinders measured from the model's vertices: handguard (r 2.1) along the bore, pistol grip (r 1.5)
    # raked back about 16 degrees
    grip.set_editor_property("handguard_centre", unreal.Vector(0.0, 30.0, -0.2))
    grip.set_editor_property("handguard_radius", 2.1)
    grip.set_editor_property("pistol_grip_centre", unreal.Vector(0.0, -6.9, -9.3))
    grip.set_editor_property("pistol_grip_axis", unreal.Vector(0.0, -0.28, -0.96))
    grip.set_editor_property("pistol_grip_radius", 1.5)
    # the trigger blade, just ahead of the grip (the right index finger rests on it)
    grip.set_editor_property("trigger_point", unreal.Vector(0.0, -4.3, -5.5))
    ak.set_editor_property("grip", grip)
    ok = unreal.EditorAssetLibrary.save_loaded_asset(ak, False)
    unreal.log("apply_ak_grip: saved " + str(ok))


main()
