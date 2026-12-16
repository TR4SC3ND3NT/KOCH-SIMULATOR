# A/B perf runs in one -game session: for every route point and every named set of console commands, let it settle, then
# record frame times (and a CSV profile with per-pass GPU times). Used to tune the Mac preset; works on any platform.
# Run: UnrealEditor KochSimulator.uproject /Game/KochSimulator/Maps/L_GreyboxTest -game -windowed -ResX=1920 -ResY=1080
#        -csvGpuStats -ExecCmds="py <absolute path>/Scripts/Unreal/perf_ab.py"      (a relative path is not found on Mac)
# Env: KOCH_AB = JSON file: {"setup": [cmds], "warmup": s, "settle": s, "measure": s, "shots": bool,
#                            "points": [[name, x, y, z, yaw], ...], "configs": [[name, [cmds]], ...], "out": file}
import json
import os
import time

import unreal

CFG = json.load(open(os.environ["KOCH_AB"]))
SETTLE, MEASURE = CFG.get("settle", 4.0), CFG.get("measure", 6.0)
S = {"pc": None, "t": 0.0, "phase": "init", "job": 0, "dt": [], "out": [], "handle": None, "last": 0.0}
JOBS = [(p, c) for p in CFG["points"] for c in CFG["configs"]]


def run(cmd):
    unreal.SystemLibrary.execute_console_command(S["pc"].get_world(), cmd, S["pc"])


def place(point):
    # hover at the eye position, no collision or gravity, unseen by the AI (as UKochShotSubsystem does)
    pc = S["pc"]
    pawn = pc.get_controlled_pawn()
    if pawn is None:
        unreal.log_warning("perf_ab: no pawn, {} not reached".format(point[0]))
        return
    pawn.set_editor_property("tags", [t for t in pawn.get_editor_property("tags") if str(t) != "Player"])
    pawn.get_component_by_class(unreal.CharacterMovementComponent).set_movement_mode(unreal.MovementMode.MOVE_FLYING)
    pawn.set_actor_location(unreal.Vector(*point[1:4]), False, True)
    pc.set_control_rotation(unreal.Rotator(roll=0.0, pitch=-3.0, yaw=point[4]))


def begin(job):
    point, config = JOBS[job]
    if job == 0 or JOBS[job - 1][0] != point:
        place(point)
    for cmd in config[1]:
        run(cmd)
    S["phase"], S["t"] = "settle", time.monotonic()
    if job == 0 or JOBS[job - 1][0] != point:
        S["t"] += CFG.get("travel", 8.0)   # World Partition cells and Lumen cards stream in


def finish(job):
    dts = sorted(S["dt"])
    n = len(dts)
    point, config = JOBS[job]
    at = S["pc"].get_controlled_pawn().get_actor_location()
    row = {"viewport": list(S["pc"].get_viewport_size()), "at": [round(at.x), round(at.y), round(at.z)], "point": point[0], "config": config[0], "frames": n, "avg_ms": 1000.0 * sum(dts) / n,
           "p50_ms": 1000.0 * dts[n // 2], "p99_ms": 1000.0 * dts[min(n - 1, int(n * 0.99))], "max_ms": 1000.0 * dts[-1]}
    S["out"].append(row)
    unreal.log("perf_ab: {point} {config} avg {avg_ms:.1f} ms p50 {p50_ms:.1f} p99 {p99_ms:.1f} max {max_ms:.1f} n {frames} view {viewport} at {at}".format(**row))
    json.dump(S["out"], open(CFG["out"], "w"), indent=1)


def tick(_dt):
    now = time.monotonic()
    real_dt, S["last"] = now - S["last"], now
    if S["pc"] is None:
        S["pc"] = next((p for p in unreal.ObjectIterator(unreal.PlayerController) if p.get_world() and p.get_controlled_pawn()), None)
        if S["pc"] is None:
            return
        S["pc"].set_ignore_move_input(True)   # a mouse over the window must not move the measured view
        S["pc"].set_ignore_look_input(True)
        for cmd in CFG.get("setup", []):
            run(cmd)
        S["phase"], S["t"] = "warmup", now
    elapsed = now - S["t"]
    if S["phase"] == "warmup" and elapsed > CFG.get("warmup", 20.0):
        begin(0)
    elif S["phase"] == "settle" and elapsed > SETTLE:
        S["phase"], S["t"], S["dt"] = "measure", now, []
        run("csvprofile start")
    elif S["phase"] == "measure":
        S["dt"].append(real_dt)
        if elapsed > MEASURE:
            run("csvprofile stop")
            finish(S["job"])
            if CFG.get("shots"):
                run("HighResShot 1")
            S["phase"], S["t"] = "gap", now
    elif S["phase"] == "gap" and elapsed > 1.5:
        S["job"] += 1
        if S["job"] < len(JOBS):
            begin(S["job"])
        else:
            S["phase"] = "done"
            run("quit")
            unreal.unregister_slate_post_tick_callback(S["handle"])


S["handle"] = unreal.register_slate_post_tick_callback(tick)
