#!/bin/bash
# One iteration of the kill-physics loop (R3): build the editor target, run the kill self-test in a standalone -game process
# (koch.KillTest via -killtest, see KochKillTestSubsystem.h), print the per-case numbers and write a labelled contact sheet.
# The editor must be closed (Build.bat). Windows, Git Bash.
#   Scripts/Unreal/Combat/kill_loop.sh [sheet.png] [extra game args, e.g. -killtestclass=/Game/.../BP_X.BP_X_C]
set -u
ROOT="$(cd "$(dirname "$0")/../../.." && pwd -W)"
UE="${UE_ROOT:-C:/Program Files/Epic Games/UE_5.8}"
OUT="$ROOT/Saved/KillTest"
SHEET="${1:-$OUT/sheet.png}"
shift || true

BUILD="$("$UE/Engine/Build/BatchFiles/Build.bat" KochSimulatorEditor Win64 Development -Project="$ROOT/KochSimulator.uproject" -WaitMutex)"
echo "$BUILD" | grep -E 'error|warning C|Result:'
echo "$BUILD" | grep -q 'Result: Succeeded' || { echo "build failed, test not run"; exit 1; }
rm -rf "$OUT"
"$UE/Engine/Binaries/Win64/UnrealEditor.exe" "$ROOT/KochSimulator.uproject" L_GreyboxTest -game -windowed \
  -ResX=1600 -ResY=900 -unattended -killtest -killtestquit "$@" -log=KillTest.log >/dev/null 2>&1
grep -a -E 'KillTest|Ensure|LogPhysics.*(Warning|Error)' "$ROOT/Saved/Logs/KillTest.log" | sed 's/^.*LogKochSimulator: Display: //'
uv run --no-project --with pillow python -I "$ROOT/Scripts/Unreal/anim/contact_sheet.py" "$OUT" "$SHEET" 6
