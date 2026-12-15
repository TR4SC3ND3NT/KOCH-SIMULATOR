# Records a full-run video of the game (cutscenes + autoplayed gameplay) the way Scripts/Unreal/Combat/record_kill.sh
# does: the engine dumps every frame (-dumpmovie) on a fixed 30 fps clock (-benchmark -fps=30), so the video timing is
# exact and nothing on screen can leak into it; ffmpeg joins the frames. The editor must be closed. No audio (the audio
# clock is real time, the frame clock is not). Windows PowerShell:
#   Scripts/Unreal/story/record_run.ps1 [-Out Saved/Video/run.mp4] [-Width 1280] [-Height 720] [-MaxMinutes 7]
param(
    [string]$Out = "",
    [int]$Width = 1280,
    [int]$Height = 720,
    [int]$MaxMinutes = 7
)
$Root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
$UE = if ($env:UE_ROOT) { $env:UE_ROOT } else { "D:\EG\UE_5.8" }
$FFmpeg = if ($env:FFMPEG) { $env:FFMPEG } else { (Get-ChildItem "D:\EG\ffmpeg" -Recurse -Filter ffmpeg.exe | Select-Object -First 1).FullName }
if (-not $Out) { $Out = Join-Path $Root "Saved\Video\run.mp4" }
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
$Frames = Join-Path $Root "Saved\Screenshots\WindowsEditor"
if (Test-Path $Frames) { Remove-Item -Recurse -Force $Frames }

# -autoplay skips the menu and drives the player; koch.AutoplayGod keeps him alive so the run always finishes
$Args = @("`"$Root\KochSimulator.uproject`"", "L_GreyboxTest", "-game", "-windowed", "-ResX=$Width", "-ResY=$Height",
          "-unattended", "-benchmark", "-fps=30", "-dumpmovie", "-autoplay", "-NoVerifyGC", "-log=RunVideo.log",
          "-ExecCmds=`"koch.AutoplayGod 1, koch.DirectorDebug 1, t.MaxFPS 0`"")
$p = Start-Process -FilePath "$UE\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $Args -PassThru
# frames come at whatever speed the PC renders; stop at the end of the run or after MaxMinutes of game time
$Limit = $MaxMinutes * 60 * 30
while (-not $p.HasExited) {
    Start-Sleep -Seconds 20
    $n = (Get-ChildItem $Frames -Filter *.png -ErrorAction SilentlyContinue | Measure-Object).Count
    $log = Join-Path $Root "Saved\Logs\RunVideo.log"
    $ended = (Test-Path $log) -and (Select-String -Path $log -Pattern "Autoplay: stopped|Prologue.End" -Quiet)
    Write-Host ("frames {0} ({1:N0} s of game)" -f $n, ($n / 30))
    if ($n -ge $Limit -or ($ended -and $n -gt 0)) {
        Start-Sleep -Seconds 15   # the end card and the last frames
        Stop-Process -Id $p.Id -Force
        break
    }
}
$First = Get-ChildItem $Frames -Filter *.png | Sort-Object Name | Select-Object -First 1
if (-not $First) { Write-Error "no frames in $Frames"; exit 1 }
$Pattern = $First.Name -replace '\d{5}\.png$', '%05d.png'
& $FFmpeg -loglevel error -y -framerate 30 -i (Join-Path $Frames $Pattern) -c:v libx264 -preset veryfast -crf 22 -pix_fmt yuv420p $Out
Get-Item $Out | Select-Object FullName, Length
