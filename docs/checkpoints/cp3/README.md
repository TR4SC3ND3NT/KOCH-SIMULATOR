# Checkpoint 3 (Thu 2026-12-10): playable loop

**Goal:** start to end of the prologue, with one combat or tension moment.

## Hand-in
| Item | Where |
|---|---|
| Playtest notes (2 players from outside the team) | [Playtest notes](#playtest-notes) below, plus each session's `Saved/Playtest/*.csv` |
| Recorded full run | `C:\Dev\KOCH_Builds\CP3\video\KOCH_CP3_full_run.mp4` (1080p, H.264; kept outside Git with the packaged build) |
| Updated cut list | [Cut list](#cut-list) below |
| Packaged build | `C:\Dev\KOCH_Builds\CP3` (Win64 Development, kept out of Git) |

## In the build
1. **Main menu:** Play, Settings, Quit. The settings cover display, quality, upscaler, FOV, mouse sensitivity and invert, subtitles and volumes. They also open from the pause menu (Esc or P).
2. **Fade-in on the street** at the bus stop. The opening scene is off until a reviewed version exists (`koch.OpeningScene 1` shows the draft). The hero is seen in true first person: his own body and hands, with the AK-47 packed in the guitar case on his back.
3. **Gate encounter**, the tension moment:
   - The turnstile refuses the hero (red light and buzz). The guard walks out, stops in front of him and questions him while the site stays calm. His lines are `TODO_LORE` placeholders until the lore author writes them.
   - **Win:**
     - **Quiet:** pepper spray (4) blinds him; then the knife (3, or quick melee V) takes him down.
     - **Loud:** an AK kill (1) also raises the site alarm.
     - Either way the turnstile opens and the objective changes.
   - **Fail:** waiting, walking away or a wounding hit makes him draw and shoot, and the alarm brings the alley guards.
4. **Alley, park and yard:**
   - All five enemy types patrol or hold posts: Guard (pistol), Interceptor (SMG), Flanker (shotgun), Heavy (LMG) and Donk (AK).
   - Alert levels run Calm → Suspicious → Alarm → Search, shown top-left, with PA and radio lines.
   - A body that a guard sees raises the alarm.
   - Guards warn-fire first, at most two shoot at once, hurt guards fall back, and they rush you while you reload.
   - Dead enemies drop guns and ammo; pick them up with E.
   - KOCH screens and three readable documents (E) are placed along the route.
5. **Block C hall:** reaching it shows the end card, then the game returns to the menu.
6. **Death:** you respawn at the last checkpoint (gate, inside the gate, alley, yard). Nearby guards are cleared and you get 3 s of grace.
7. **Optional boss**, off by default: `koch.Boss 1` in the console. The KOCH security chief waits in the yard with a riot shield. He is vulnerable only when his visor flashes before an attack, and he releases a security dog.

**Combat:**
- Simulated bullets hit body zones: a head hit kills, 2–3 torso hits kill, a leg hit buckles the knee and an arm hit can knock the gun away.
- Every hit gives a directional flinch and a per-surface impact: sparks on metal, dust on concrete, splinters on wood, blood on flesh. Muzzle flash, smoke, occasional tracers and ejected brass.
- **Kills:** a 2-frame hit-stop, a headshot crunch and a heavy body fall. Some enemies die slowly (crawl, call for help) and some surrender.
- **Staggered enemies** can be finished with V.
- **Getting hurt:** a view jolt toward the shooter, blood at the screen edges, a heartbeat at low health.

**Controls:**

| Action | Key |
|---|---|
| Move / look | WASD / mouse |
| Sprint / crouch (hold) | Left Shift / Left Ctrl or C |
| Fire / use | LMB |
| Aim | RMB |
| AK-47, pistol, knife, pepper spray | 1–4 (also the mouse wheel) |
| Shotgun, SMG, LMG (after picking one up) | 5–7 |
| Quick melee / finisher / takedown | V |
| Frag / flashbang | G / F |
| Holster / draw | Q |
| Fire mode | B |
| Reload | R |
| Talk / use / pick up | E |
| Pause | Esc or P |

## Playtest notes
Write what the player did, not what they said. Each session also writes `Saved/Playtest/<date>.csv` next to the game: beat times, deaths with location and cause, and places where the player stood still for more than 20 s.

| | Player 1 | Player 2 |
|---|---|---|
| Who (not on the team), date | | |
| Finished start to end without help? | | |
| Time to the gate / through the gate / to the hall | | |
| How they got past the guard (spray, knife, gun, died) | | |
| Deaths (where, by what) | | |
| Where they got stuck or hesitated (from the CSV idle spots) | | |
| What they tried that the game did not support | | |

### Internal playtest (team, 2026-12-09, packaged build) and what changed
- **Respawn death loop.** After the first death the player respawned beside alerted guards and died 9 times in a row, about every 12 s (from the CSV). Fixed: guards near the respawn are cleared, the player gets 3 s of grace, and there are new alley and yard checkpoints.
- **Early alarm.** The site went to Alarm 0.8 s after the turnstile refused him, because the alley guards saw him through the gate bars. Fixed: the questioning stays calm until the encounter resolves.
- **Unfair aim.** Fixed: the first shots warn, aim ramps up over 2.5 s, at most two enemies shoot at once, and enemy damage is lower on Medium.
- **Floating weapon.** The weapon floated while running, there was no reload animation, and the arms looked robotic. Fixed: true first person, where the camera is in the hero's own body and the AK-47 is held in his hands.
- **Weapon look.** The weapon wobbled, Ctrl crouch toggled and the bullets looked like toys. Fixed: weighty weapon motion, hold-to-crouch, real muzzle flash, tracers and brass, per-surface impacts.
- **Tree smear.** Trees smeared into streaks ("grass lag"): the wind optimization left stale bone velocities. Fixed.
- **Enemies ignoring the player.** Fixed: guards react within 15 m in view and within 40 m of gunfire.

## Cut list
Updated 2026-12-09, in the guide's order:
1. **Story, quests, branching dialogue beyond the guard:** cut. The gate dialogue is the only dialogue, and its lines are placeholders until the canon text exists.
2. **Face-check turnstiles:** cut. The turnstile refuses through a simple trigger.
3. **Extra weapons and items beyond the rifle and one tool:** kept, not cut. The AK-47, knife and pepper spray are the core. The pistol, shotgun, SMG, LMG and grenades also came in early, but the guide would cut them first if anything breaks.
4. **Garden and areas off the street → gate → hall route:** the park next to the route is in (enemies only). Everything else off the route is cut.
5. **Scan-based MetaHuman characters:** cut. The guards and the hero are MetaHumans built from presets. The hero still wears a stand-in outfit until a suit asset is chosen.
6. **Open-world / sandbox features:** cut.

## The guide's questions
- **Can a stranger finish it without us explaining?** TODO: answer from the playtest notes.
- **The one thing we would fix with another day:** TODO: answer after the playtests.
