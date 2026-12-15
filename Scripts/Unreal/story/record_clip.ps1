# Records a short clip of the game with UI (review of a cutscene or a beat): starts L_GreyboxTest in -game, captures
# every frame with -capturevideo on a fixed 30 fps clock, stops after -Seconds of game time and encodes an mp4.
# The opening cutscene plays at the start by itself; -Exec runs console commands after load (e.g. koch.Autoplay 1).
#   Scripts/Unreal/story/record_clip.ps1 -Out Saved/Video/opening.mp4 -Seconds 45 [-Offscreen] [-Exec "koch.God 1"]
param(
    [string]$Out = "",
    [int]$Seconds = 45,
    [switch]$Offscreen,
    [string]$Exec = "koch.God 1",
    [string]$Extra = ""
)
$Root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
$UE = if ($env:UE_ROOT) { $env:UE_ROOT } else { "D:\EG\UE_5.8" }
$FFmpeg = (Get-ChildItem "D:\EG\ffmpeg" -Recurse -Filter ffmpeg.exe | Select-Object -First 1).FullName
if (-not $Out) { $Out = Join-Path $Root "Saved\Video\clip.mp4" }
New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
$Frames = Join-Path $Root "Saved\ClipFrames"
if (Test-Path $Frames) { Remove-Item -Recurse -Force $Frames }
$Args = @("`"$Root\KochSimulator.uproject`"", "L_GreyboxTest", "-game", "-windowed", "-ResX=1280", "-ResY=720", "-unattended",
          "-benchmark", "-fps=30", "-capturevideo", "-capturefolder=$Frames", "-NoVerifyGC", "-log=ClipVideo.log",
          "-ExecCmds=`"$Exec`"")
if ($Offscreen) { $Args += "-RenderOffscreen" }
if ($Extra) { $Args += $Extra.Split(' ') }
$p = Start-Process -FilePath "$UE\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList $Args -PassThru
$Limit = $Seconds * 30
while (-not $p.HasExited) {
    Start-Sleep -Seconds 10
    $n = (Get-ChildItem $Frames -Filter *.png -ErrorAction SilentlyContinue | Measure-Object).Count
    if ($n -ge $Limit) { Stop-Process -Id $p.Id -Force; break }
}
$All = Get-ChildItem $Frames -Filter *.png | Sort-Object Name
if (-not $All) { Write-Error "no frames in $Frames"; exit 1 }
$i = 0
foreach ($f in $All) { Rename-Item $f.FullName ("seq_{0:D6}.png" -f $i); $i++ }
& $FFmpeg -loglevel error -y -framerate 30 -i (Join-Path $Frames 'seq_%06d.png') -c:v libx264 -preset veryfast -crf 20 -pix_fmt yuv420p $Out
Write-Host "frames $i -> $Out"
