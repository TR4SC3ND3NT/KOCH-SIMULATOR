# Offline video capture of an autoplayed run on any platform (R4 tools): on a fixed clock every 1/30 s of
# game time is rendered as a high-resolution shot without HUD. UKochFrameCapture (with HUD) gets no frames on Mac.
# Writes <out>/f_<tick>.png (jpg not supported by the engine's shots) and <out>/ticks.csv: tick, level, player x, y, z.
# Run: UnrealEditor KochSimulator.uproject /Game/KochSimulator/Maps/L_GreyboxTest -game -windowed -benchmark -fps=30 -unattended
#        -autoplay -ExecCmds="koch.AutoplayGod 2,koch.AutoplayShowcase 1,koch.SaveDisabled 1,py <absolute path to this file>"
# The world steps once per shot (measured on 5.8.4), so -fps=30 gives shots 1/30 s apart. About 0.33 s per shot on an M5.
# One scene instead of a run: leave out -autoplay, set KOCH_REC_AT=x,y,z (stand there) and KOCH_REC_CMDS=tick:command;...
# Env: KOCH_REC_OUT (folder), KOCH_REC_SIZE (1920x1080), KOCH_REC_TICKS (stop after), KOCH_REC_SKIP (first ticks not shot)
import os
import time

import unreal

OUT = os.environ["KOCH_REC_OUT"]
SIZE = os.environ.get("KOCH_REC_SIZE", "1920x1080")
LAST = int(os.environ.get("KOCH_REC_TICKS", "18000"))
SKIP = int(os.environ.get("KOCH_REC_SKIP", "0"))
AT = [float(v) for v in os.environ.get("KOCH_REC_AT", "").split(",") if v]
CMDS = [(int(c.split(":", 1)[0]), c.split(":", 1)[1]) for c in os.environ.get("KOCH_REC_CMDS", "").split(";") if c]
os.makedirs(OUT, exist_ok=True)
CSV = open(os.path.join(OUT, "ticks.csv"), "w")
S = {"pc": None, "n": 0, "handle": None}


def tick(_dt):
    pc = S["pc"]
    if pc is None or not unreal.SystemLibrary.is_valid(pc):
        S["pc"] = next((p for p in unreal.ObjectIterator(unreal.PlayerController) if p.get_world()), None)
        return
    S["n"] += 1
    n = S["n"]
    pawn = pc.get_controlled_pawn()
    at = pawn.get_actor_location() if pawn else unreal.Vector()
    CSV.write(f"{n},{unreal.GameplayStatics.get_current_level_name(pc)},{at.x:.0f},{at.y:.0f},{at.z:.0f}\n")
    if AT and n <= SKIP:
        time.sleep(0.05)            # the place streams in real time, the clock here is faster
    if n in (2, 60, 120) and AT and pawn:
        pawn.set_actor_location(unreal.Vector(*AT), False, True)
    for when, cmd in CMDS:
        if when == n:
            unreal.SystemLibrary.execute_console_command(pc.get_world(), cmd, pc)
    if n % 100 == 1:
        CSV.flush()
        unreal.log(f"record_frames: tick {n}")      # ties log lines (story events) to ticks
    if n > SKIP:
        unreal.SystemLibrary.execute_console_command(pc.get_world(), f"HighResShot filename={OUT}/f_{n:06d}.png {SIZE}", pc)
    if n >= LAST:
        unreal.unregister_slate_post_tick_callback(S["handle"])
        CSV.close()
        unreal.SystemLibrary.execute_console_command(pc.get_world(), "quit", pc)


S["handle"] = unreal.register_slate_post_tick_callback(tick)
