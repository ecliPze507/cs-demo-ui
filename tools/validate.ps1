<#
.SYNOPSIS
  M4 validation of one demo: plays segments of it in the SEPARATE CS2 copy with the HUD logging every tick
  (tools/testbench.ps1 -Csv), then checks the logs against the offline reference (tools/compare_reference.py).

  Each segment is "tick:player": seek to that demo tick and spectate that player number (spec_player takes the
  player's controller entity index, the shot report's "slot"; names don't work, and a player who is dead then isn't
  switched to, so seek to a round start). spec_player runs from an actions file (<demo>.dem.json) SPEC_DELAY ticks
  after the seek, next to a hard link of the demo in -OutDir\demo: run with the seek, it came before the seek landed,
  which put the camera back on the default player (4 of 4 pro segments, 4 Nov 2026). The logs (<demo>-<tick>[-p<N>]
  .csv, .players.csv, .frames.csv, .undrawn.csv, .shots.csv, .graph.csv, .log), the reference and the results
  (summary.json, report.txt) go to -OutDir. Steam must be running; CS2 starts once per segment, windowed. Never
  touches Steam's own install (testbench.ps1 refuses).

.EXAMPLE
  powershell -NoProfile -File tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\match -Segments 20000:1,60000:4
  powershell -NoProfile -Command "& tools\validate.ps1 -Demo ..\demos\match.dem -OutDir ..\m4\t3-off -Segments 20000:1 -GameArgs '+cl_demo_predict','0'"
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
    # The reference CSV; written by out\reference\reference.exe when it, or the shots, player_hurt events or round
    # starts next to it (<name>.shots.csv, <name>.hurts.csv, <name>.rounds.csv), don't exist yet.
    [string]$Reference = '',
    # Reads every ground state as unknown (testbench.ps1 -ForceGroundUnknown, measurement spec G5).
    [switch]$ForceGroundUnknown,
    # Fields the schema lookup misses on purpose (testbench.ps1 -HideField), e.g.
    # 'CCSPlayerPawn::m_bIsScoped,m_weaponMode'.
    [string]$HideField = '',
    # Passed to testbench.ps1: another plugin build (e.g. the last release's, to tell a new mismatch from an old one),
    # the history file the plugin reads, as the launcher gives it (tools/history; docs/history.md), and the test copy.
    [string]$Dll = '',
    [string]$HistoryFile = '',
    [string]$GameRoot = '',
    # Also write <label>.drawn.csv, a row per frame on the spectated player as it's about to be drawn (testbench.ps1
    # -DrawnLog).
    [switch]$DrawnLog,
    # More demo actions, objects with tick and cmd, e.g. a player switch or a seek. In-process only (tools/ingame/run.ps1
    # "Actions"). An action fires again each time playback passes its tick, so a seek back repeats.
    [object[]]$MoreActions = @()
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
# powershell -File passes "20000:1,60000:4" as one string.
$Segments = @($Segments | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Demo = (Resolve-Path $Demo).Path
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$name = [IO.Path]::GetFileNameWithoutExtension($Demo)

if (-not $Reference) { $Reference = Join-Path $OutDir "$name.reference.csv" }
$base = [IO.Path]::ChangeExtension($Reference, $null).TrimEnd('.') -replace '\.reference$', ''
$shots, $hurts, $rounds = "$base.shots.csv", "$base.hurts.csv", "$base.rounds.csv"
if ($Reference, $shots, $hurts, $rounds | Where-Object { -not (Test-Path $_) }) {
    $tool = Join-Path $Repo 'out\reference\reference.exe'
    if (-not (Test-Path $tool)) { throw "Build the reference tool first: tools\build.ps1 -Ci builds $tool" }
    & $tool -demo $Demo -out $Reference -shots $shots -hurts $hurts -rounds $rounds
    if ($LASTEXITCODE) { throw "reference.exe failed for $Demo" }
}

# spec_player once the seek has landed (see the synopsis).
$specDelay = 16
$actions = @()
foreach ($segment in $Segments) {
    $tick, $player = $segment -split ':'
    if ($player) { $actions += [ordered]@{ tick = [int]$tick + $specDelay; cmd = "spec_player $player" } }
}
foreach ($a in $MoreActions) { $actions += [ordered]@{ tick = [int]$a.tick; cmd = [string]$a.cmd } }
$playDemo = $Demo
if ($actions.Count) {
    $json = ConvertTo-Json -Depth 4 -InputObject @([ordered]@{ actions = @($actions | Sort-Object { $_.tick }) })
    $playDemo = New-DemoLink $Demo (Join-Path $OutDir 'demo') $json
}

$logs = @()
foreach ($segment in $Segments) {
    $tick, $player = $segment -split ':'
    $commands = "demo_gototick $tick"
    if ($AfterSeek) { $commands += ";$AfterSeek" }
    $label = Join-Path $OutDir ("$name-$tick" + $(if ($player) { "-p$player" } else { '' }))

    # In-process, so -GameArgs stays an array. testbench.ps1 throws when the cleanup fails, exits 1 when the plugin
    # didn't hook or the demo didn't play.
    & (Join-Path $PSScriptRoot 'testbench.ps1') -Flavour hud -Runs 1 -Csv -PlaySeconds $PlaySeconds -Exec $commands `
        -GameArgs $GameArgs -Demo $playDemo -ForceGroundUnknown:$ForceGroundUnknown -Dll $Dll -HistoryFile $HistoryFile `
        -HideField $HideField -GameRoot $GameRoot -LogName $label -DrawnLog:$DrawnLog
    if ($LASTEXITCODE) { throw "segment ${segment}: the plugin didn't hook or the demo didn't play" }

    if (-not (Test-Path "$label.csv")) { throw "No HUD log for segment $segment" }
    $logs += "$label.csv"
}

$compare = @($Reference) + $logs + @('--shots', $shots, '--rounds', $rounds, '--hurts', $hurts,
    '--json', (Join-Path $OutDir 'summary.json'))
& python -I (Join-Path $PSScriptRoot 'compare_reference.py') @compare | Write-Utf8Tee (Join-Path $OutDir 'report.txt')
exit $LASTEXITCODE
