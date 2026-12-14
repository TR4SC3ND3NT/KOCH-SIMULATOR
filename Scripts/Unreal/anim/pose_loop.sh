#!/bin/bash
# One iteration of the animation improve loop (R3): build the editor target, run the player pose self-test in a standalone
# -game process (koch.PoseTest via -posetest, see KochPoseTestSubsystem.h), print the per-stage numbers and write a
# labelled contact sheet of the screenshots. The editor must be closed (Build.bat). Windows, Git Bash.
#   Scripts/Unreal/anim/pose_loop.sh [sheet.png]        (default sheet: Saved/PoseTest/sheet.png)
set -u
ROOT="$(cd "$(dirname "$0")/../../.." && pwd -W)"
UE="${UE_ROOT:-C:/Program Files/Epic Games/UE_5.8}"
OUT="$ROOT/Saved/PoseTest"
SHEET="${1:-$OUT/sheet.png}"

BUILD="$("$UE/Engine/Build/BatchFiles/Build.bat" KochSimulatorEditor Win64 Development -Project="$ROOT/KochSimulator.uproject" -WaitMutex)"
echo "$BUILD" | grep -E 'error|warning C|Result:'
echo "$BUILD" | grep -q 'Result: Succeeded' || { echo "build failed, test not run"; exit 1; }
rm -rf "$OUT"
"$UE/Engine/Binaries/Win64/UnrealEditor.exe" "$ROOT/KochSimulator.uproject" L_GreyboxTest -game -windowed \
  -ResX=1600 -ResY=900 -NoSound -unattended -posetest -posetestquit -log=PoseTest.log >/dev/null 2>&1
grep -a -E 'PoseTest' "$ROOT/Saved/Logs/PoseTest.log" | sed 's/^.*LogKochSimulator: Display: //'
uv run --no-project --with pillow python -I "$ROOT/Scripts/Unreal/anim/contact_sheet.py" "$OUT" "$SHEET" 5
