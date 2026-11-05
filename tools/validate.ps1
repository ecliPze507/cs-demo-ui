<#
.SYNOPSIS
  M4 validation of one demo: plays segments of it in the SEPARATE CS2 copy with the HUD logging every tick
  (tools/testbench.ps1 -Csv), then checks the logs against the offline reference (tools/compare_reference.py).

  Each segment is "tick:player": seek to that demo tick and spectate that player number (spec_player takes the
  player's controller entity index, the shot report's "slot"; names don't work, and a player who is dead then isn't
  switched to, so seek to a round start). spec_player runs from an actions file (<demo>.dem.json) SPEC_DELAY ticks
  after the seek, next to a hard link of the demo in -OutDir\demo: run with the seek, it came before the seek landed,
  which put the camera back on the default player (4 of 4 pro segments, 4 Nov 2026). The logs,
  the reference and the results (summary.json, report.txt) go to -OutDir. Steam must be running; CS2 starts once per
  segment, windowed. Never touches Steam's own install (testbench.ps1 refuses).

.EXAMPLE
  powershell -NoProfile -File tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\match -Segments 20000:1,60000:4
  powershell -NoProfile -File tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\t3-off -Segments 20000:1 -GameArgs '+cl_demo_predict','0'
  powershell -NoProfile -File tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\slow-0.1 -Segments 20000:1 -AfterSeek 'demo_timescale 0.1' -PlaySeconds 320
#>
param(
    [Parameter(Mandatory)] [string]$Demo,
    [Parameter(Mandatory)] [string]$OutDir,
    [Parameter(Mandatory)] [string[]]$Segments,
    [int]$PlaySeconds = 120,
    # Extra launch options for every segment, e.g. '+cl_demo_predict','0' (test T3).
    [string[]]$GameArgs = @(),
    # Console commands run after each segment's seek, e.g. 'demo_timescale 0.1' (slow motion).
    [string]$AfterSeek = '',
    # The reference CSV; written by out\reference\reference.exe when it doesn't exist yet, with the shots and the
    # player_hurt events next to it (<name>.shots.csv, <name>.hurts.csv).
    [string]$Reference = '',
    # Reads every ground state as unknown (testbench.ps1 -ForceGroundUnknown, measurement spec G5).
    [switch]$ForceGroundUnknown,
    # Passed to testbench.ps1: another plugin build (e.g. the last release's, to tell a new mismatch from an old one),
    # and the history file the plugin reads, as the launcher gives it (tools/history; docs/history.md).
    [string]$Dll = '',
    [string]$HistoryFile = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$Demo = (Resolve-Path $Demo).Path
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$gameRoot = (Resolve-Path (Join-Path $root '..\cs2-test')).Path
$name = [IO.Path]::GetFileNameWithoutExtension($Demo)

if (-not $Reference) { $Reference = Join-Path $OutDir "$name.reference.csv" }
$shots = [IO.Path]::ChangeExtension($Reference, $null).TrimEnd('.') -replace '\.reference$', ''
$hurts = "$shots.hurts.csv"
$shots = "$shots.shots.csv"
if (-not (Test-Path $Reference) -or -not (Test-Path $shots) -or -not (Test-Path $hurts)) {
    $tool = Join-Path $root 'out\reference\reference.exe'
    if (-not (Test-Path $tool)) { throw "Build the reference tool first: go build -o out\reference\reference.exe .\tools\reference" }
    & $tool -demo $Demo -out $Reference -shots $shots -hurts $hurts
    if ($LASTEXITCODE) { throw "reference.exe failed for $Demo" }
}
# The round starts (<name>.rounds.csv), for the round and first-shot checks (G12).
$rounds = $shots -replace '\.shots\.csv$', '.rounds.csv'
if (-not (Test-Path $rounds)) {
    $tool = Join-Path $root 'out\reference\reference.exe'
    $scratch = Join-Path $OutDir "$name.rounds-pass.reference.csv"
    & $tool -demo $Demo -out $scratch -rounds $rounds
    if ($LASTEXITCODE) { throw "reference.exe failed for $Demo" }
    Remove-Item $scratch
}

# spec_player once the seek has landed (see the synopsis): an actions file the plugin plays (sequences.cpp), next to a
# hard link of the demo, so the original demo never gets one.
$specDelay = 16
$actions = @()
foreach ($segment in $Segments) {
    $tick, $player = $segment -split ':'
    if ($player) { $actions += [ordered]@{ tick = [int]$tick + $specDelay; cmd = "spec_player $player" } }
}
$playDemo = $Demo
if ($actions.Count) {
    $linkFolder = Join-Path $OutDir 'demo'
    New-Item -ItemType Directory -Force $linkFolder | Out-Null
    $playDemo = Join-Path $linkFolder "$name.dem"
    if (-not (Test-Path $playDemo)) { New-Item -ItemType HardLink -Path $playDemo -Target $Demo | Out-Null }
    $json = ConvertTo-Json -Depth 4 -InputObject @([ordered]@{ actions = @($actions | Sort-Object { $_.tick }) })
    [IO.File]::WriteAllText("$playDemo.json", $json)
}

$logs = @()
foreach ($segment in $Segments) {
    $tick, $player = $segment -split ':'
    $commands = "demo_gototick $tick"
    if ($AfterSeek) { $commands += ";$AfterSeek" }
    $label = "$name-$tick" + $(if ($player) { "-p$player" } else { '' })

    # In-process, so -GameArgs stays an array; testbench.ps1 throws on failure.
    & (Join-Path $PSScriptRoot 'testbench.ps1') -Flavour hud -Runs 1 -Csv -PlaySeconds $PlaySeconds -Exec $commands `
        -GameArgs $GameArgs -Demo $playDemo -ForceGroundUnknown:$ForceGroundUnknown -Dll $Dll -HistoryFile $HistoryFile

    $csv = Join-Path $gameRoot 'testbench-run1.csv'
    if (-not (Test-Path $csv)) { throw "No HUD log for segment $segment" }
    Move-Item $csv (Join-Path $OutDir "$label.csv") -Force
    Move-Item (Join-Path $gameRoot 'testbench-run1-players.csv') (Join-Path $OutDir "$label.players.csv") -Force -ErrorAction SilentlyContinue
    # Read by compare_reference.py next to the log (the glide check).
    Move-Item (Join-Path $gameRoot 'testbench-run1-frames.csv') (Join-Path $OutDir "$label.frames.csv") -Force -ErrorAction SilentlyContinue
    Move-Item (Join-Path $gameRoot 'testbench-run1-undrawn.csv') (Join-Path $OutDir "$label.undrawn.csv") -Force -ErrorAction SilentlyContinue
    Move-Item (Join-Path $gameRoot 'testbench-run1-shots.csv') (Join-Path $OutDir "$label.shots.csv") -Force -ErrorAction SilentlyContinue
    Move-Item (Join-Path $gameRoot 'testbench-run1.log') (Join-Path $OutDir "$label.log") -Force -ErrorAction SilentlyContinue
    $logs += Join-Path $OutDir "$label.csv"
}

$report = Join-Path $OutDir 'report.txt'
$compare = @($Reference) + $logs + @('--shots', $shots, '--rounds', $rounds, '--hurts', $hurts,
    '--json', (Join-Path $OutDir 'summary.json'))
& python -I (Join-Path $PSScriptRoot 'compare_reference.py') @compare |
    Tee-Object -FilePath $report
exit $LASTEXITCODE
