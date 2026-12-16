# Edits the full run video (record_run.ps1) into a ~5-minute showcase: finds the story beats in the run log, maps them to
# video time through the capture frames' write times, cuts the segments in order with short crossfades and lays the
# game's own score under them (the stems from make_music.py, chosen per segment: calm, tension, combat, boss, resolve).
# Run with any Python 3 (no packages):
#   python Scripts/Unreal/story/make_showcase_cut.py <run.mp4> <frames dir> <RunVideo.log> <music wav dir> <out.mp4> [playtest csv] [game audio wav]
import datetime
import glob
import os
import re
import subprocess
import sys

FPS = 30.0
FFMPEG = os.environ.get("FFMPEG") or next(iter(glob.glob(r"D:\EG\ffmpeg\**\ffmpeg.exe", recursive=True)), "ffmpeg")
LOG_TIME = re.compile(r"^\[(\d{4})\.(\d{2})\.(\d{2})-(\d{2})\.(\d{2})\.(\d{2}):(\d{3})\]")

# beat -> (log pattern, seconds before, seconds after, music stem)
BEATS = [
    ("menu, settings, loading", None, 0.0, 60.0, "S_Music_Ambient"),               # from the first frame up to the opening
    ("opening", r"Cinematics: Prologue\.Start plays", 0.0, 40.0, "S_Music_Ambient"),
    ("gate and alley", r"CSV Gate\.Won|Gate\.Won", 0.0, 22.0, "S_Music_Tension"),
    ("first fight", r"CSV Alarm\.Raised|Director: horde", 1.0, 34.0, "S_Music_Combat"),
    ("to the boss", r"showcase cut to the boss", 0.0, 12.0, "S_Music_Tension"),
    ("boss intro", r"Cinematics: Boss\.Intro plays", 0.0, 14.0, "S_Music_Boss"),
    ("boss fight", r"Boss: fight started", 0.0, 45.0, "S_Music_Boss"),
    ("boss down", r"Cinematics: Boss\.Defeated plays|Boss: defeated", 0.0, 10.0, "S_Sting_Resolve"),
    ("garden", r"showcase on to the garden|CSV Garden\.Reached", 0.0, 16.0, "S_Music_Tension"),
    ("hold-out", r"CSV Finale\.Start|Finale\.Start", 0.0, 32.0, "S_Music_Combat"),
    ("outro", r"Cinematics: Prologue\.End plays|CSV Prologue\.End", 0.0, 25.0, "S_Music_Ambient"),
    ("end and credits", r"CSV Cinematic\.(End|Skipped)\.Prologue\.End|EndCard|Credits", 0.0, 75.0, "S_Music_Ambient"),
]
MUSIC_UNDER_GAME = 0.35   # music level while the game's own sound plays (steps, shots, hits, voices)


def log_events(path):
    out = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = LOG_TIME.match(line)
            if m:
                y, mo, d, h, mi, s, ms = (int(g) for g in m.groups())
                t = datetime.datetime(y, mo, d, h, mi, s, ms * 1000, tzinfo=datetime.timezone.utc).timestamp()
                out.append((t, line.rstrip()))
    return out


def csv_events(path):
    """Playtest_<local start>.csv rows (session_s, event, detail) as (real time, "CSV event detail")."""
    out = []
    if not path or not os.path.exists(path):
        return out
    m = re.search(r"(\d{4})-(\d{2})-(\d{2})_(\d{2})-(\d{2})-(\d{2})", os.path.basename(path))
    start = datetime.datetime(*(int(g) for g in m.groups())).timestamp()   # local time, like the frame files
    with open(path, encoding="utf-8", errors="replace") as f:
        next(f, None)
        for row in f:
            cols = row.rstrip().split(",")
            try:
                out.append((start + float(cols[0]), "CSV %s %s" % (cols[1], cols[2] if len(cols) > 2 else "")))
            except (ValueError, IndexError):
                pass
    return out


def frame_times(frames_dir):
    files = sorted(glob.glob(os.path.join(frames_dir, "seq_*.png")))
    return [os.path.getmtime(f) for f in files]


def video_time_for(real_t, times):
    # first frame written at or after the event
    lo, hi = 0, len(times) - 1
    while lo < hi:
        mid = (lo + hi) // 2
        if times[mid] < real_t:
            lo = mid + 1
        else:
            hi = mid
    return lo / FPS


def main():
    video, frames_dir, log_path, music_dir, out = sys.argv[1:6]
    events = sorted(log_events(log_path) + csv_events(sys.argv[6] if len(sys.argv) > 6 else ""))
    game_wav = sys.argv[7] if len(sys.argv) > 7 and os.path.exists(sys.argv[7]) else ""
    times = frame_times(frames_dir)
    total = len(times) / FPS
    # the game audio (autoplay's output recording, frame clock with -deterministicaudio) starts at this log line
    audio_hit = next((t for t, l in events if "Autoplay: recording audio" in l), None)
    audio_start = video_time_for(audio_hit, times) if (game_wav and audio_hit) else None
    starts = []
    cursor_real = 0.0
    for name, pattern, before, length, stem in BEATS:
        if pattern is None:
            start = 0.0
        else:
            hit = next(((t, l) for t, l in events if t > cursor_real and re.search(pattern, l)), None)
            if not hit:
                print("beat not found, skipped:", name)
                continue
            cursor_real = hit[0]
            start = max(0.0, video_time_for(hit[0], times) - before)
        starts.append((name, start, length, stem))
    segments = []
    for i, (name, start, length, stem) in enumerate(starts):
        end = min(total, start + length)
        if i + 1 < len(starts):
            end = min(end, starts[i + 1][1])  # never past the next beat: no repeats, nothing skipped at a cut
        if segments and start < segments[-1][2]:
            start = segments[-1][2]
        if end - start < 3.0:
            print("beat too short, skipped:", name)
            continue
        segments.append((name, start, end, stem))
        print("%-24s %7.1f -> %7.1f  (%s)" % (name, start, end, stem))

    tmp = os.path.join(os.path.dirname(out), "cut_parts")
    os.makedirs(tmp, exist_ok=True)
    parts = []
    music_offset = {}
    for i, (name, start, end, stem) in enumerate(segments):
        dur = end - start
        part = os.path.join(tmp, "part_%02d.mp4" % i)
        wav = os.path.join(music_dir, stem + ".wav")
        off = music_offset.get(stem, 0.0)
        music_offset[stem] = off + dur
        fade = min(0.6, dur / 4)
        vf = "fade=t=in:st=0:d=%.2f,fade=t=out:st=%.2f:d=%.2f" % (fade, dur - fade, fade)
        af = "afade=t=in:st=0:d=%.2f,afade=t=out:st=%.2f:d=%.2f,volume=0.8" % (fade, dur - fade, fade)
        cmd = [FFMPEG, "-loglevel", "error", "-y", "-ss", "%.3f" % start, "-t", "%.3f" % dur, "-i", video]
        game_off = (start - audio_start) if audio_start is not None else -1.0
        if os.path.exists(wav) and game_off >= 0.0:
            # the game's sound on top, the score under it
            cmd += ["-stream_loop", "-1", "-ss", "%.3f" % off, "-t", "%.3f" % dur, "-i", wav,
                    "-ss", "%.3f" % game_off, "-t", "%.3f" % dur, "-i", game_wav,
                    "-filter_complex",
                    "[1:a]volume=%.2f,aresample=48000[m];[2:a]aresample=48000,apad[g];[g][m]amix=inputs=2:duration=shortest:normalize=0,%s[a]"
                    % (MUSIC_UNDER_GAME, af.replace(",volume=0.8", "")),
                    "-map", "0:v", "-map", "[a]"]
        elif os.path.exists(wav):
            cmd += ["-stream_loop", "-1", "-ss", "%.3f" % off, "-t", "%.3f" % dur, "-i", wav,
                    "-map", "0:v", "-map", "1:a", "-af", af]
        else:
            cmd += ["-f", "lavfi", "-t", "%.3f" % dur, "-i", "anullsrc=r=48000:cl=stereo", "-map", "0:v", "-map", "1:a"]
        cmd += ["-vf", vf, "-c:v", "libx264", "-preset", "veryfast", "-crf", "20", "-pix_fmt", "yuv420p",
                "-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-shortest", part]
        subprocess.run(cmd, check=True)
        parts.append(part)
    listfile = os.path.join(tmp, "list.txt")
    with open(listfile, "w", encoding="utf-8") as f:
        for p in parts:
            f.write("file '%s'\n" % p.replace("\\", "/"))
    subprocess.run([FFMPEG, "-loglevel", "error", "-y", "-f", "concat", "-safe", "0", "-i", listfile, "-c", "copy", out], check=True)
    print("showcase:", out, "%.1f s" % sum(e - s for _, s, e, _ in segments))


if __name__ == "__main__":
    main()
