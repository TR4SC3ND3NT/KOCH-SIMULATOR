# Frame times over a whole autoplayed run (cutscenes, fights, streaming), for hitches that a standing view cannot show.
# Logs fps and every hitch per 10 s window, optionally takes screenshots, writes a CSV (seconds, frame ms, x, y, z).
# Run: UnrealEditor KochSimulator.uproject /Game/KochSimulator/Maps/L_GreyboxTest -game -fullscreen -autoplay
#        -ExecCmds="koch.AutoplayGod 1,koch.SaveDisabled 1,py <absolute path>/Scripts/Unreal/perf_route.py"
# Env: KOCH_ROUTE_OUT = CSV path, KOCH_ROUTE_SECONDS (default 420), KOCH_ROUTE_SHOTS = seconds between shots (0 = none)
import os
import time

import unreal

OUT = open(os.environ["KOCH_ROUTE_OUT"], "w")
SECONDS = float(os.environ.get("KOCH_ROUTE_SECONDS", "420"))
SHOTS = float(os.environ.get("KOCH_ROUTE_SHOTS", "0"))
S = {"pc": None, "t0": 0.0, "last": 0.0, "win": [], "win_t": 0.0, "shot_t": 0.0, "skip": 0, "handle": None}


def run(cmd):
    unreal.SystemLibrary.execute_console_command(S["pc"].get_world(), cmd, S["pc"])


def tick(_dt):
    now = time.monotonic()
    if S["pc"] is None or not unreal.SystemLibrary.is_valid(S["pc"]):   # also after a map change
        S["pc"] = next((p for p in unreal.ObjectIterator(unreal.PlayerController) if p.get_world() and p.get_controlled_pawn()), None)
        S["t0"] = S["t0"] or now
        S["last"] = S["win_t"] = S["shot_t"] = now
        return
    ms, S["last"] = 1000.0 * (now - S["last"]), now
    t = now - S["t0"]
    pawn = S["pc"].get_controlled_pawn()
    at = pawn.get_actor_location() if pawn else unreal.Vector()
    if S["skip"] > 0:
        S["skip"] -= 1          # frames around our own screenshot do not count
    else:
        S["win"].append(ms)
        OUT.write(f"{t:.3f},{ms:.2f},{at.x:.0f},{at.y:.0f},{at.z:.0f}\n")
    if now - S["win_t"] >= 10.0 and S["win"]:
        w = sorted(S["win"])
        unreal.log("perf_route: t {:.0f} fps {:.0f} p99 {:.0f} ms max {:.0f} ms over50 {} at {:.0f} {:.0f}".format(
            t, 1000.0 * len(w) / sum(w), w[int(len(w) * 0.99)], w[-1], sum(1 for x in w if x > 50.0), at.x, at.y))
        S["win"], S["win_t"] = [], now
        OUT.flush()
    if SHOTS and now - S["shot_t"] >= SHOTS:
        S["shot_t"], S["skip"] = now, 12
        run("HighResShot 1")
    if t > SECONDS:
        unreal.unregister_slate_post_tick_callback(S["handle"])
        OUT.close()
        run("quit")


S["handle"] = unreal.register_slate_post_tick_callback(tick)
