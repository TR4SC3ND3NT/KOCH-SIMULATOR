# Session log: full game and showcase video (2026-12-15 / 16)

Branch with the work: `feat/r2/game-shell-and-cinematics`.

## What was asked

- Turn the prototype into a full game: lore and route, cutscenes, loading screens with location photos, NPCs that hunt the player, Left 4 Dead / The Last of Us style gameplay, bosses.
- Make it longer, with more and more varied enemies (Left 4 Dead style).
- Recolor the red buildings to dark blue.
- Cutscenes with the hero's own character and real animation: the bus ride, the walk to the gate, the guard kill, then gameplay. No foot sliding.
- Merge the teammate's changes.
- A 5-minute video from the main menu to the credits:
  - main menu, settings and loading screen;
  - cutscenes, gameplay and bosses;
  - an ending with scrolling credits;
  - NPC dialogue text;
  - sound.
- No "TODO" text anywhere in the video.
- Loading screens like CS2: a location photo, a tip and LOADING.
- Test with independent reviews, fix, commit and push the branch (not main).

## Decisions made with the user

- The gate guard scene is fully cinematic.
- Locked LFS assets may be locked and edited.
- Commit and push the branch, not main.
- The bus model is a CC0 download (Grab3D).
- Draft lore text replaces the `TODO_LORE` placeholders. Drafts are in `docs/lore/proposals/`; the canon folder is untouched.

## Systems added (C++, `Source/KochSimulator`)

### Cutscenes
- `Narrative/KochCinematicData`: data-driven Level Sequences with subtitles, captions, letterbox, skip and fades.
- `Narrative/KochCinematicSubsystem`:
  - plays a scene on a story event and moves the player to the scene's mark;
  - takes over the real actors it binds (the gate guard): AI paused and no controller turning;
  - a kill at the end is quiet;
  - the player can't be damaged during a scene.
- `KochCinematicCharacter` / `KochCinematicVehicle`: the hero double built from the hero look asset; the city bus with turning wheels.
- `UI/KochCinematicWidget`: the letterbox, subtitles and hold-to-skip.

### AI and pacing
- `AI/KochDirectorSubsystem`, a Left 4 Dead style director:
  - intensity, then build-up, peak and relax;
  - hordes and specials;
  - a finale hold-out (`koch.FinaleSeconds`).
- `AI/KochHunter` ("The Cleaner"): a stalker that never dies; it retreats when knocked down.
- `AI/KochSpecials`: the Charger (riot shield) and the Gasser (tear gas). `Combat/KochGasCloud`.
- `AI/KochBoss` / `KochBossArena`: boss phases, the shield breaking, enrage, the intro and defeat scenes.

### Music and saves
- `Narrative/KochMusicSubsystem`: adaptive music stems.
- `Save/*`: autosave at checkpoints with screenshot thumbnails, Continue and Chapters.

### UI
- `UI/KochLoadingScreen`: a full-screen location photo with a slow push-in, a tip, and LOADING with pulsing dots and a moving bar.
- `UI/KochWaypointWidget`, `UI/KochCreditsWidget` (scrolling credits), the main menu showcase tour (`-showcase`).
- `UI/KochFrameCapture`: video capture with the UI included; the loading screen is rendered frame by frame.

### Autoplay
`AI/KochAutoplaySubsystem` plays the whole run for videos:
- `koch.AutoplayGod 2`: hits land and health drops, but the hero never dies.
- `koch.AutoplayShowcase 1`: cuts ahead to the boss and the garden finale.

## Content and scripts (`Scripts/Unreal`)

- `story/make_cinematics.py` builds 4 scenes:
  - **Opening:** the bus arrives, the hero steps off at the door, crosses at the zebra, is refused at the turnstile, the real guard comes out and questions him, spray and knife, then through the gate.
  - **BossIntro, BossDefeated, Outro.**
- `story/import_bus.py`, `recolor_koch_blue.py`, `ai/setup_hunter.py`, `ai/setup_specials.py`, `ai/setup_campaign.py` (the garden chapter: gazebos hold-out, west exit), `story/place_story_props.py`, `story/import_loading_images.py`, `story/make_music.py`.
- `story/record_run.ps1` records the full run at a fixed 30 fps with the UI.
- `story/make_showcase_cut.py` edits it into the showcase: it finds the beats in the log and lays the music (and the game sound when recorded) under each segment.

## Fixes from the reviews

- The hero showed before the bus stopped (two spawn tracks): fixed.
- The guard spun and attacked from 2 m away, facing the wrong way: he now stops at arm's reach, faces the hero, and the yaw keys take the short way.
- Cameras below the ground and the A-pose (automatic Sequencer tracks): removed.
- The OS login name in the kill feed: replaced by "Hero".
- Grey loading photo: the texture is now compiled before it shows.
- Checker-pattern shields: now painted steel, and they drop on death.
- The autoplay getting stuck behind a pillar: it now pushes on.
- Repeated barks: a per-line cooldown.
- The director stuck in relax: fixed.
- Cutscene assets didn't save: the LFS files were read-only; now locked and made writable.
- The 14 code-review findings: the end-card softlock, damage during scenes, boss abort/death edge cases, the hunter on respawn, music leaking across levels, the skip hold getting stuck, and others.

## Known limits

- **Gun animation pack:** the first-person rifle pack's Blueprints folder (and the `Audio/Classes`, `Audio/Submixes` folders) were never committed. The authored arms animation doesn't compile on a fresh clone, so the video uses the procedural gun hold (`koch.AuthoredArms 0`).
- **Acting:** the cutscene acting uses template clips (attack, hit, death) until mocap is recorded.
- **Placeholder in the booth:** a white mannequin stands in the gate booth and shows in some shots.
- **Sound in the video:** game sound recording needs `-deterministicaudio` and the autoplay audio fix (committed after the first run). The first showcase video has music only.
- **NPC weapon holds:** enemies' weapon holds and their standing-still combat still need animation work.

## How to make the video

```powershell
# rebuild the cutscenes (editor closed; LS_/CIN_ assets locked and writable)
UnrealEditor.exe KochSimulator.uproject -ExecutePythonScript=<runner that runs Scripts/Unreal/story/make_cinematics.py> -unattended -RenderOffscreen
# record (about 35 min on an RTX 3060; 960x540 is faster)
powershell -File Scripts\Unreal\story\record_run.ps1 -Out Saved\Video\run.mp4 -Width 960 -Height 540 -MaxMinutes 7 -Offscreen -FramesDir Saved\VideoFramesB
# cut the showcase
python Scripts\Unreal\story\make_showcase_cut.py Saved\Video\run.mp4 Saved\VideoFramesB Saved\Logs\RunVideo.log Saved\KochGenerated\Music Saved\Video\KOCH_showcase.mp4 <Saved\Playtest\Playtest_*.csv> [Saved\BouncedWavFiles\KochAutoplay.wav]
```
