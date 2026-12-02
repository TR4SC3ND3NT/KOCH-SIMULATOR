# Checkpoint 2 (Thu 2026-12-03): Block C hall, staff, HUD

Azamat's part (R2, characters and animation). The hall materials, props and level lighting belong to R1 and are not covered here.

## Hand-in
| Item | Where |
|---|---|
| Screenshots (hall, staff, gate guard, Donk, Pudge) | this folder, `cp2_*.jpg` |
| decisions.md entries (Donk combat and spawn, Pudge) | [docs/decisions.md](../../decisions.md) |
| Video | recorded by hand from the build |

## What works
- **KOCH staff:** unarmed NPCs. The gate guard stands, two staff walk between the hall, the classroom and the stairs to the second floor, one patrols the yard. They ignore the player and the squad radio.
- **Interaction prompt:** looking at a staff member shows "[E] Talk to <name>". E plays a short placeholder line.
- **Donk:** AK-47 model and sounds, hitscan shots, strafing and counter-strafing, spawns at random inside the campus. Easy aims at the body, Medium 20 % head, Hard always head. The player respawns on death.
- **Pudge:** big fat hook enemy. Throws a meat hook, pulls the player and slows him, never kills. Picks forward, back or the same spot before the throw.
- **Hall lighting:** warm ceiling lights placed at run time, switched on near the player, shadows on, less blue fog.

## Not done
- Hall PBR materials and props (R1, the level files are locked).
- Hero and guard final models: the hero is still the first-person mannequin.
- Staff use the Mannequin body for now, no final models.
- Staff routes across floors are from estimated coordinates and need a walk-through.

## How to turn it on
Spawns, staff, nav and hall lights are driven by `Config/UserGame.ini` and `Config/UserEngine.ini`. Both are kept out of Git (`.git/info/exclude`), so a fresh clone shows none of it until those files are copied over.

## Assets (R2)
| Asset | State | Source and licence |
|---|---|---|
| Donk (BP, AK, sounds, kill icons) | Working | AK model by lokeig, CC-BY-NC-4.0 (non-commercial) |
| Pudge (BP, hook) | Working | Model by muddyriversoff, CC-BY-4.0. Valve character, the team rule against Valve content applies: Azamat takes the call |
| KOCH staff NPCs | Placeholder bodies, walking | Epic Mannequin animations |
| Checkpoint guard | Idle placeholder | Epic Mannequin |
| Hero | Placeholder | First-person mannequin |
