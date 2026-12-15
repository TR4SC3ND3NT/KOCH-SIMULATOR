#!/bin/bash
# Records the kill self-test as a video for review (R3): builds the editor target, runs koch.KillTest standalone with the hero
# firing his own AK at guards who fight back (-killtestrealfire, no screenshot stalls), and makes an mp4 of
# the engine's own frame dump. The editor must be closed (Build.bat). Windows, Git Bash.
#   Scripts/Unreal/Combat/record_kill.sh [out.mp4]        (default Saved/KillTest/kill.mp4)
set -u
ROOT="$(cd "$(dirname "$0")/../../.." && pwd -W)"
UE="${UE_ROOT:-C:/Program Files/Epic Games/UE_5.8}"
OUT="${1:-$ROOT/Saved/KillTest/kill.mp4}"
mkdir -p "$(dirname "$OUT")"

BUILD="$("$UE/Engine/Build/BatchFiles/Build.bat" KochSimulatorEditor Win64 Development -Project="$ROOT/KochSimulator.uproject" -WaitMutex)"
echo "$BUILD" | grep -E 'error|warning C|Result:'
echo "$BUILD" | grep -q 'Result: Succeeded' || { echo "build failed, nothing recorded"; exit 1; }

# the engine saves every rendered frame (-dumpmovie) on a fixed 30 fps clock (-benchmark -fps=30): no window capture, so
# nothing on top of the game window can end up in the video, and playback timing is exact
FRAMES="$ROOT/Saved/Screenshots/WindowsEditor"
rm -rf "$FRAMES"
"$UE/Engine/Binaries/Win64/UnrealEditor.exe" "$ROOT/KochSimulator.uproject" L_GreyboxTest -game -windowed -ResX=960 -ResY=540 \
  -unattended -benchmark -fps=30 -dumpmovie -killtest -killtestquit -killtestrealfire -killtestnoshots -log=KillVideo.log >/dev/null 2>&1
FIRST="$(ls "$FRAMES" | head -1)"
[ -n "$FIRST" ] || { echo "no frames in $FRAMES"; exit 1; }
PATTERN="$(echo "$FIRST" | sed -E 's/[0-9]{5}\.png$/%05d.png/')"
ffmpeg -loglevel error -y -framerate 30 -i "$FRAMES/$PATTERN" -c:v libx264 -preset veryfast -crf 26 -pix_fmt yuv420p "$OUT"
rm -rf "$FRAMES"
grep -a -E 'KillTest (head|chest|stomach|shotgun|leg|arm|gut) ' "$ROOT/Saved/Logs/KillVideo.log" | sed 's/^.*LogKochSimulator: Display: //' | cut -c1-120
ls -la "$OUT"
