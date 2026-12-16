# UE 5.8 editor script (R1 lighting stand-in): reads the modelled ceiling fixtures of Block C from the level (corridor
# panels, classroom LED panels, stair and entrance lights) and writes one lamp per fixture group into Config/DefaultGame.ini
# ([/Script/KochSimulator.KochInteriorLightingSubsystem]). UKochInteriorLightingSubsystem places and switches them at run
# time. The first version of this list lived in Config/UserGame.ini, which Git ignores, so it was lost with that PC.
# Idempotent. Run: UnrealEditor-Cmd KochSimulator.uproject -run=pythonscript -script=<absolute path to this file>
import collections
import os
import re

import unreal

LEVEL = "/Game/KochSimulator/Maps/L_GreyboxTest"
SECTION = "[/Script/KochSimulator.KochInteriorLightingSubsystem]"
SETTINGS = ["; made by Scripts/Unreal/make_interior_lights.py from the fixtures modelled in Block C", "LightingMap=L_GreyboxTest", "LightLumens=3200.0",
            "LightRadius=1000.0", "LightColor=(R=1.0,G=0.94,B=0.84,A=1.0)", "OnDistance=1700.0", "FogDensityScale=0.35"]
DROP = 14.0        # cm below the fixture


def main():
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).load_level(LEVEL)
    res = unreal.WorldPartitionBlueprintLibrary.get_actor_descs()
    groups = collections.defaultdict(list)
    for d in list((res[-1] if isinstance(res, tuple) else res) or []):
        label, b = str(d.get_editor_property("label")), d.get_editor_property("bounds")
        lo, hi = b.get_editor_property("min"), b.get_editor_property("max")
        at = ((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, lo.z)
        m = re.match(r"GBS_INT_C_Floors_(F\d)_CeilPanel_\d+_(\d+)$", label)
        if m:
            groups["corridor", m.group(1), m.group(2)].append(at)          # the two panels of one bay
        m = re.match(r"GBS_INT_C_Floors_(F\d)_(R\d+)_LED_", label)
        if m:
            groups["room", m.group(1), m.group(2)].append(at)
        m = re.match(r"GBS_INT_C_(?:F1_|Floors_)(F\d)_(Stair[EW])_WallLight$", label)
        if m:
            x = at[0] + (-110.0 if m.group(2) == "StairE" else 110.0)      # off the wall, over the landing
            groups["stair", m.group(1), m.group(2)].append((x, at[1] + 60.0, at[2] + 20.0))
    spots = {k: tuple(sum(p[i] for p in v) / len(v) for i in range(3)) for k, v in groups.items()}
    # the ground floor has no panels of its own in the model: the same bays and rooms, one storey (330 cm) down
    for (kind, floor, name), (x, y, z) in list(spots.items()):
        if floor == "F2" and kind in ("corridor", "room"):
            spots[kind, "F1", name] = (x, y, z - 330.0)
    spots["entrance", "F1", "0"] = (19160.0, -420.0, 925.0 + DROP)
    lines = ["+LightSpots=(X=%.0f,Y=%.0f,Z=%.0f)" % (x, y, z - DROP) for _, (x, y, z) in sorted(spots.items())]
    path = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_config_dir()), "DefaultGame.ini")
    text = open(path, encoding="utf-8").read()
    text = re.sub(r"\n*" + re.escape(SECTION) + r".*?(?=\n\[|\Z)", "", text, flags=re.S).rstrip("\n")
    with open(path, "w", encoding="utf-8") as f:
        f.write(text + "\n\n" + "\n".join([SECTION] + SETTINGS + lines) + "\n")
    count = collections.Counter((k[0], k[1]) for k in spots)
    unreal.log_warning("make_interior_lights: %d lamps %s" % (len(spots), dict(count)))


main()
