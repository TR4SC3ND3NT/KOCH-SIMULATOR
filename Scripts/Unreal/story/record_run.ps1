# Records a full-run video of the game (cutscenes + autoplayed gameplay) the way Scripts/Unreal/Combat/record_kill.sh
# does: the engine dumps every frame (-dumpmovie) on a fixed 30 fps clock (-benchmark -fps=30), so the video timing is
# exact and nothing on screen can leak into it; ffmpeg joins the frames. The editor must be closed. Game audio: -deterministicaudio renders sound on the frame clock;
# autoplay records it (koch.AutoplayRecordAudio) to Saved/BouncedWavFiles/KochAutoplay.wav. Windows PowerShell:
#   Scripts/Unreal/story/record_run.ps1 [-Out Saved/Video/run.mp4] [-Width 1280] [-Height 720] [-MaxMinutes 7]
param(
    [switch]$Offscreen,
    [string]$FramesDir = "",
    [string]$Out = "",
    [int]$Width = 1280,
    [int]$Height = 720,
    [int]$MaxMinutes = 10
)
$Root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
$UE = if ($env:UE_ROOT) { $env:UE_ROOT } else { "D:\EG\UE_5.8" }
$FFmpeg = if ($env:FFMPEG) { $env:FFMPEG } else { (Get-ChildItem "D:\EG\ffmpeg" -Recurse -Filter ffmpeg.exe | Select-Object -First 1).FullName }
if (-not $Out) { $Out = Join-Path $Root "Saved\Video\run.mp4" }
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
$Frames = if ($FramesDir) { $FramesDir } else { Join-Path $Root "Saved\VideoFrames" }
if (Test-Path $Frames) { Remove-Item -Recurse -Force $Frames }

# -showcase starts on the main menu, opens Settings, presses Play and autoplays the run (koch.AutoplayGod keeps the hero alive);
# after the outro, end card and credits it is back on the menu and quits
$Args = @("`"$Root\KochSimulator.uproject`"", "-game", "-windowed", "-ResX=$Width", "-ResY=$Height",
          "-unattended", "-benchmark", "-fps=30", "-capturevideo", "-capturefolder=$Frames", "-showcase", "-NoVerifyGC", "-log=RunVideo.log",
          "-deterministicaudio",   # audio rendered on the frame clock, so the recorded WAV stays in sync with the frames
          "-ExecCmds=`"koch.AutoplayGod 2, koch.AuthoredArms 0, koch.AutoplayShowcase 1, koch.FinaleSeconds 20, sg.ShadowQuality 2, sg.GlobalIlluminationQuality 2, sg.ReflectionQuality 2, sg.EffectsQuality 2, koch.AutoplayRecordAudio 1, koch.DirectorDebug 0, t.MaxFPS 0, r.MotionBlurQuality 0`"")
if ($Offscreen) { $Args += "-RenderOffscreen" }
$p = Start-Process -FilePath "$UE\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $Args -PassThru
# frames come at whatever speed the PC renders; stop at the end of the run or after MaxMinutes of game time
$Limit = $MaxMinutes * 60 * 30
while (-not $p.HasExited) {
    Start-Sleep -Seconds 20
    $n = (Get-ChildItem $Frames -Filter *.png -ErrorAction SilentlyContinue | Measure-Object).Count
    $log = Join-Path $Root "Saved\Logs\RunVideo.log"
    $ended = (Test-Path $log) -and (Select-String -Path $log -Pattern "Autoplay: stopped|Prologue.End" -Quiet)
    Write-Host ("frames {0} ({1:N0} s of game)" -f $n, ($n / 30))
    if ($n -ge $Limit) {
        Start-Sleep -Seconds 15   # the end card and the last frames
        Stop-Process -Id $p.Id -Force
        break
    }
}
# the capture numbers frames by engine tick; map loads leave gaps: renumber so the encoder reads one unbroken run
$All = Get-ChildItem $Frames -Filter *.png | Sort-Object Name
if (-not $All) { Write-Error "no frames in $Frames"; exit 1 }
$i = 0
foreach ($f in $All) { Rename-Item $f.FullName ("seq_{0:D6}.png" -f $i); $i++ }
$First = Get-ChildItem $Frames -Filter seq_*.png | Sort-Object Name | Select-Object -First 1
if (-not $First) { Write-Error "no frames in $Frames"; exit 1 }
$Pattern = 'seq_%06d.png'
& $FFmpeg -loglevel error -y -framerate 30 -i (Join-Path $Frames $Pattern) -c:v libx264 -preset veryfast -crf 22 -pix_fmt yuv420p $Out
Get-Item $Out | Select-Object FullName, Length
