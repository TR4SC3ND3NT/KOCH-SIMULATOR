# Staged boss take for the montage (the autoplay hero tends to stand behind a tree): puts the player in the open in front of
# the security chief, strafes, aims and fires in bursts, shoots frames like record_frames.py until the boss is down.
# Run like record_frames.py but without -autoplay, with
#   -dpcvars=koch.SkipIntro=1,koch.Cinematics=0,koch.God=1,koch.Hordes=0,koch.Hunter=0,koch.SaveDisabled=1 -ExecCmds="py <this file>"
# Env: KOCH_REC_OUT, KOCH_REC_TICKS (hard stop), KOCH_REC_SKIP (ticks before the first shot: the rifle leaves its case)
import math
import os
import time

import unreal

OUT, LAST, SKIP = os.environ["KOCH_REC_OUT"], int(os.environ.get("KOCH_REC_TICKS", "1300")), int(os.environ.get("KOCH_REC_SKIP", "300"))
os.makedirs(OUT, exist_ok=True)
START = unreal.Vector(16300.0, 1750.0, 640.0)      # open paving between the arena mark and the chief's spawn
S = {"pc": None, "n": 0, "h": None, "boss": None, "down": 0, "fire": False, "yaw": -90.0, "pitch": 0.0}


def tick(_dt):
    pc = S["pc"]
    if pc is None or not unreal.SystemLibrary.is_valid(pc):
        S["pc"] = next((p for p in unreal.ObjectIterator(unreal.PlayerController) if p.get_world() and p.get_controlled_pawn()), None)
        return
    S["n"] += 1
    n, pawn = S["n"], pc.get_controlled_pawn()
    if pawn is None:
        return
    if n < 240:
        time.sleep(0.05)        # the yard streams in real time, the clock here is faster
    if n in (2, 60, 120):       # waits outside the arena's trigger, so the chief spawns on loaded ground
        pawn.set_actor_location(unreal.Vector(16300.0, 3300.0, 640.0), False, True)
    if n == 250:
        pawn.set_actor_location(START, False, True)
        pc.set_control_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=-90.0))
    if n == 150:
        inventory = pawn.get_component_by_class(unreal.KochInventoryComponent)
        inventory.toggle_holster()
    if S["boss"] is None and n % 5 == 0:
        found = unreal.GameplayStatics.get_all_actors_with_tag(pc, "KochBoss")
        S["boss"] = found[0] if found else None
        if S["boss"]:
            unreal.log(f"record_boss: boss at tick {n}")
    boss, at = S["boss"], pawn.get_actor_location()
    if boss and unreal.SystemLibrary.is_valid(boss):
        alive = not boss.actor_has_tag("Dead")
        to = boss.get_actor_location() - at
        eye = at + unreal.Vector(0.0, 0.0, 64.0)
        target = boss.get_actor_location() + unreal.Vector(0.0, 0.0, 45.0 if alive else -60.0)
        look = unreal.MathLibrary.find_look_at_rotation(eye, target)
        turn = (look.yaw - S["yaw"] + 180.0) % 360.0 - 180.0
        S["yaw"] += turn * 0.22
        S["pitch"] += (look.pitch - S["pitch"]) * 0.22
        pc.set_control_rotation(unreal.Rotator(roll=0.0, pitch=S["pitch"] + 0.4 * math.sin(n * 0.11), yaw=S["yaw"] + 0.5 * math.sin(n * 0.083)))
        if alive:
            d = math.hypot(to.x, to.y)
            side = 1.0 if (n // 70) % 2 == 0 else -1.0
            f = unreal.Vector(to.x / d, to.y / d, 0.0)
            pawn.add_movement_input(unreal.Vector(-f.y * side, f.x * side, 0.0), 0.8)
            if d > 430.0 or d < 280.0:
                pawn.add_movement_input(f, 1.0 if d > 430.0 else -0.8)
            if n > SKIP + 560 and n % 12 == 0:      # the take must end: the rifle alone is slow against the shield
                unreal.GameplayStatics.apply_damage(boss, 260.0, pc, pawn, None)
            cycle = n % 170
            want = n > SKIP - 20 and cycle < 110 and cycle % 24 < 15 and abs(turn) < 12.0
            if cycle == 112:
                pawn.do_reload()
        else:
            want = False
            S["down"] += 1
            if S["down"] == 1:
                unreal.log(f"record_boss: down at tick {n}")
        if want != S["fire"]:
            (pawn.do_start_firing if want else pawn.do_stop_firing)()
            S["fire"] = want
    if n > SKIP:
        unreal.SystemLibrary.execute_console_command(pc.get_world(), f"HighResShot filename={OUT}/f_{n:06d}.png 1920x1080", pc)
    if n >= LAST or S["down"] > 130:
        unreal.unregister_slate_post_tick_callback(S["h"])
        unreal.SystemLibrary.execute_console_command(pc.get_world(), "quit", pc)


def guarded(dt):
    try:
        tick(dt)
    except Exception:          # a broken take ends at once instead of running to the time limit
        unreal.unregister_slate_post_tick_callback(S["h"])
        unreal.SystemLibrary.execute_console_command(S["pc"].get_world(), "quit", S["pc"])
        raise


S["h"] = unreal.register_slate_post_tick_callback(guarded)
