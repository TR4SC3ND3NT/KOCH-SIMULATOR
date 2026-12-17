# Staged fight take for the montage and for trying an encounter (the autoplay hero tends to stand behind a tree): puts the
# player at a spot, then strafes, aims and fires bursts at the nearest enemy in sight; shoots frames like record_frames.py.
# Run like record_frames.py but without -autoplay, with
#   -dpcvars=koch.SkipIntro=1,koch.Cinematics=0,koch.God=1,koch.Hordes=0,koch.Hunter=0,koch.SaveDisabled=1 -ExecCmds="py <this file>"
# Env: KOCH_REC_OUT, KOCH_REC_TICKS (stop after), KOCH_REC_SKIP (ticks before the first shot: cells stream in, the rifle
#      leaves its case), KOCH_REC_WAIT=x,y,z (where he waits until tick 250), KOCH_REC_AT=x,y,z,yaw (where the take starts),
#      KOCH_REC_CMDS=tick:command;... , KOCH_REC_BOSS (part of a class name to aim at first), KOCH_REC_RANGE=min,max (cm),
#      KOCH_REC_SHOTS=0 (no frames: a quick test), KOCH_REC_BLEED=tick (from here the boss loses health by himself),
#      KOCH_REC_BOX=x0,x1,y0,y1 (he stays inside: a corridor, not its classrooms)
#      KOCH_REC_MEET=x,y,z (the boss and his nearest helpers are brought here when he has spawned: an open place for the camera)
#      KOCH_REC_ALONE=1 (only the boss: his helpers are taken away)
#      KOCH_REC_EVERY=n (a frame every n ticks: a cheap look)
import math
import os
import time

import unreal

E = os.environ
OUT, LAST, SKIP = E["KOCH_REC_OUT"], int(E.get("KOCH_REC_TICKS", "1300")), int(E.get("KOCH_REC_SKIP", "300"))
AT = [float(v) for v in E["KOCH_REC_AT"].split(",")]
WAIT = [float(v) for v in E.get("KOCH_REC_WAIT", E["KOCH_REC_AT"]).split(",")]
CMDS = [(int(c.split(":", 1)[0]), c.split(":", 1)[1]) for c in E.get("KOCH_REC_CMDS", "").split(";") if c]
BOSS, SHOTS, BLEED = E.get("KOCH_REC_BOSS", ""), E.get("KOCH_REC_SHOTS", "1") != "0", int(E.get("KOCH_REC_BLEED", "999999"))
BOX = [float(v) for v in E["KOCH_REC_BOX"].split(",")] if "KOCH_REC_BOX" in E else None
MEET = [float(v) for v in E["KOCH_REC_MEET"].split(",")] if "KOCH_REC_MEET" in E else None
EVERY = int(E.get("KOCH_REC_EVERY", "1"))
NEAR, FAR = (float(v) for v in E.get("KOCH_REC_RANGE", "280,430").split(","))
os.makedirs(OUT, exist_ok=True)
S = {"pc": None, "n": 0, "h": None, "foe": None, "fire": False, "yaw": AT[3], "pitch": 0.0, "sees": False}


def run(cmd):
    unreal.SystemLibrary.execute_console_command(S["pc"].get_world(), cmd, S["pc"])


def alive(foe):
    return unreal.SystemLibrary.is_valid(foe) and not foe.actor_has_tag("Dead")


def pick(pawn, eye):
    best, score, S["sees"] = None, 1e9, False
    for foe in unreal.GameplayStatics.get_all_actors_of_class(S["pc"], unreal.KochEnemyCharacter):
        if not alive(foe) or foe.actor_has_tag("KochGateGuard"):
            continue
        at = foe.get_actor_location()
        d = unreal.MathLibrary.vector_distance(at, eye)
        hit = unreal.SystemLibrary.line_trace_single(S["pc"], eye, at, unreal.TraceTypeQuery.TRACE_TYPE_QUERY1, False, [pawn, foe], unreal.DrawDebugTrace.NONE, True)
        hidden = hit is not None and hit.to_tuple()[0]
        if hidden:
            d += 5000.0
        if BOSS and BOSS in foe.get_class().get_name() and d > 250.0:
            d *= 0.45
        if d < score:
            best, score, S["sees"] = foe, d, not hidden
    return best


def meet():
    """Once, when the boss is there: he and three others stand at MEET."""
    foes = [f for f in unreal.GameplayStatics.get_all_actors_of_class(S["pc"], unreal.KochEnemyCharacter) if alive(f)]
    boss = next((f for f in foes if BOSS in f.get_class().get_name()), None)
    if boss:
        others = sorted((f for f in foes if f != boss), key=lambda f: unreal.MathLibrary.vector_distance(f.get_actor_location(), boss.get_actor_location()))
        for i, foe in enumerate([boss] + others[:3]):
            foe.set_actor_location(unreal.Vector(MEET[0] + 130.0 * (i % 2), MEET[1] + 170.0 * ((i + 1) // 2) * (1 if i % 2 else -1), MEET[2]), False, True)
        S["met"] = True


def tick(_dt):
    pc = S["pc"]
    if pc is None or not unreal.SystemLibrary.is_valid(pc):
        S["pc"] = next((p for p in unreal.ObjectIterator(unreal.PlayerController) if p.get_world() and p.get_controlled_pawn()), None)
        return
    S["n"] += 1
    n, pawn = S["n"], pc.get_controlled_pawn()
    for when, cmd in CMDS:
        if when == n:
            run(cmd)
    if n == 2:      # the game shields the player until the gate is won
        for old in list(unreal.GameplayStatics.get_all_actors_with_tag(pc, "KochGateGuard")) + list(unreal.GameplayStatics.get_all_actors_of_class(pc, unreal.KochGateEncounter)):
            old.destroy_actor()
    if n < 240:
        time.sleep(0.05)        # the place streams in real time, the clock here is faster
    if pawn:
        if n in (2, 60, 120, 180):
            pawn.set_actor_location(unreal.Vector(*WAIT[:3]), False, True)
        if n == 150:
            pawn.get_component_by_class(unreal.KochInventoryComponent).toggle_holster()
        if n == 250:
            pawn.set_actor_location(unreal.Vector(*AT[:3]), False, True)
            pc.set_control_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=AT[3]))
        if MEET and n > 262 and not S.get("met"):
            meet()
        if E.get("KOCH_REC_ALONE") and n > 250 and n % 5 == 0:
            for other in unreal.GameplayStatics.get_all_actors_of_class(pc, unreal.KochEnemyCharacter):
                if BOSS not in other.get_class().get_name():
                    other.destroy_actor()
        at = pawn.get_actor_location()
        eye = at + unreal.Vector(0.0, 0.0, 64.0)
        if n > 250 and (n % 15 == 0 or (S["foe"] and not alive(S["foe"]))):
            S["foe"] = pick(pawn, eye)
        foe, want, turn = S["foe"], False, 180.0
        scene = pawn.get_editor_property("hidden")      # a cutscene runs
        boss = S.get("boss")
        if boss is None and n > 250 and n % 10 == 0 and BOSS:
            S["boss"] = next((f for f in unreal.GameplayStatics.get_all_actors_of_class(pc, unreal.KochEnemyCharacter) if alive(f) and BOSS in f.get_class().get_name()), None)
        if boss and "fell" not in S and not alive(boss):
            S["fell"] = n
        if n > 250 and not scene and boss and n - S.get("fell", n + 999) in range(120) and unreal.SystemLibrary.is_valid(boss):      # watch him fall
            mesh = boss.get_editor_property("mesh")
            down = mesh.get_socket_location("spine_03") if mesh.does_socket_exist("spine_03") else boss.get_actor_location()
            look = unreal.MathLibrary.find_look_at_rotation(eye, down)
            S["yaw"] += ((look.yaw - S["yaw"] + 180.0) % 360.0 - 180.0) * 0.12
            S["pitch"] += (max(-35.0, min(28.0, look.pitch)) - S["pitch"]) * 0.12
        elif n > 250 and not scene and not (foe and alive(foe) and S["sees"]):      # nobody in sight: watch the way they come, no wall shooting
            turn = (AT[3] + 25.0 * math.sin(n * 0.02) - S["yaw"] + 180.0) % 360.0 - 180.0
            S["yaw"] += turn * 0.06
            S["pitch"] *= 0.94
            mid = unreal.Vector((BOX[0] + BOX[1]) / 2 - at.x, (BOX[2] + BOX[3]) / 2 - at.y, 0.0) if BOX else unreal.Vector(AT[0] - at.x, AT[1] - at.y, 0.0)
            if mid.length() > 80.0:
                pawn.add_movement_input(mid.normal(), 0.5)
        elif n > 250 and foe and alive(foe) and not scene:
            to = foe.get_actor_location() - at
            look = unreal.MathLibrary.find_look_at_rotation(eye, foe.get_actor_location() + unreal.Vector(0.0, 0.0, 45.0))
            turn = (look.yaw - S["yaw"] + 180.0) % 360.0 - 180.0
            S["yaw"] += turn * 0.2
            S["pitch"] += (max(-28.0, min(28.0, look.pitch)) - S["pitch"]) * 0.2
            d = max(1.0, math.hypot(to.x, to.y))
            f, side = unreal.Vector(to.x / d, to.y / d, 0.0), 1.0 if (n // 60) % 2 == 0 else -1.0
            pawn.add_movement_input(unreal.Vector(-f.y * side, f.x * side, 0.0), 0.6)
            if d > FAR or d < NEAR:
                pawn.add_movement_input(f, 0.8 if d > FAR else -0.9)
            if BOX:      # no step beyond the edge
                out = unreal.Vector((at.x < BOX[0]) - (at.x > BOX[1]), (at.y < BOX[2]) - (at.y > BOX[3]), 0.0)
                pawn.add_movement_input(out, 2.5)
            cycle = n % 170
            want = n > SKIP - 10 and cycle < 115 and cycle % 22 < 14 and abs(turn) < 14.0
            if cycle == 117:
                pawn.do_reload()
            if n >= BLEED and n % 12 == 0 and BOSS and BOSS in foe.get_class().get_name():
                unreal.GameplayStatics.apply_damage(foe, 200.0, pc, pawn, None)
        if n > 250 and not scene:
            pc.set_control_rotation(unreal.Rotator(roll=0.0, pitch=S["pitch"] + 0.4 * math.sin(n * 0.11), yaw=S["yaw"] + 0.5 * math.sin(n * 0.083)))
        if want != S["fire"]:
            (pawn.do_start_firing if want else pawn.do_stop_firing)()
            S["fire"] = want
        if n % 100 == 0:
            foes = [x for x in unreal.GameplayStatics.get_all_actors_of_class(pc, unreal.KochEnemyCharacter) if alive(x)]
            unreal.log(f"record_fight: tick {n} at {at.x:.0f} {at.y:.0f} {at.z:.0f}, {len(foes)} enemies, aiming at {S['foe'].get_class().get_name() if S['foe'] and alive(S['foe']) else None}")
        if not SHOTS and n % 200 == 0:      # a test run: can they reach him?
            for foe in foes:
                a = foe.get_actor_location()
                path = unreal.NavigationSystemV1.find_path_to_location_synchronously(pc, a, at, foe)
                ok = bool(path) and path.is_valid() and not path.is_partial()
                state = foe.get_component_by_class(unreal.KochAwarenessComponent).get_state()
                unreal.log(f"record_fight:   {foe.get_name()} owner {foe.get_owner()} at {a.x:.0f} {a.y:.0f} {a.z:.0f} path {ok} {state} speed {foe.get_velocity().length():.0f}")
    if n > SKIP and SHOTS and n % EVERY == 0:
        run(f"HighResShot filename={OUT}/f_{n:06d}.png 1920x1080")
    if n >= LAST:
        unreal.unregister_slate_post_tick_callback(S["h"])
        run("quit")


def guarded(dt):
    try:
        tick(dt)
    except Exception:          # a broken take ends at once instead of running to the time limit
        unreal.unregister_slate_post_tick_callback(S["h"])
        run("quit")
        raise


S["h"] = unreal.register_slate_post_tick_callback(guarded)
