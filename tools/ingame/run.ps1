<#
.SYNOPSIS
  Runs a list of tools\validate.ps1 checks on the CS2 TEST COPY, backing up and restoring the Steam cfg folder.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\run.ps1 -Runs runs.json -OutDir ..\m4\<name> [-DryRun]

  runs.json (Demo: a path, or relative to <workspace>\demos; Segment: tick:player, several separated by commas):
    [ { "Name": "mm2-r10", "Demo": "shadow_1\\MM_2.dem", "Segment": "60555:3", "Seconds": 100 },
      { "Name": "mm1-4x", "Demo": "shadow_1\\MM_1.dem", "Segment": "97562:2", "Seconds": 35,
        "After": "demo_timescale 4", "Dll": "...\\server.dll", "History": "...\\MM_1.hudhist" } ]
  Optional, as validate.ps1's: After (-AfterSeek), Dll, History (-HistoryFile), HideField, GameArgs (a list),
  Drawn (true: -DrawnLog), Actions (-MoreActions, [{"tick": 82000, "cmd": "spec_player 7"}]).
  Results go to <OutDir>\<Name>, the log to <OutDir>\<Name>.run.log. -DryRun prints the plan only.
#>
param(
    [Parameter(Mandatory)] [string]$Runs,
    [Parameter(Mandatory)] [string]$OutDir,
    [string]$GameRoot = '',
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common.psm1') -Force
$copy = Get-TestCopy $GameRoot
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
# PS 5.1's ConvertFrom-Json returns an array as one object.
$list = @((Get-Content $Runs -Raw | ConvertFrom-Json) | ForEach-Object { $_ })
$validate = Join-Path $Repo 'tools\validate.ps1'
$launchSeconds = 40

$plans = foreach ($r in $list) {
    if (-not $r.Name -or -not $r.Demo -or -not $r.Segment) { throw "each run needs Name, Demo and Segment: $r" }
    $segments = @($r.Segment | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
    $seconds = if ($r.Seconds) { $r.Seconds } else { 120 }
    $arguments = [ordered]@{
        Demo = Resolve-Demo $r.Demo; OutDir = Join-Path $OutDir $r.Name; Segments = $segments; PlaySeconds = $seconds
        GameRoot = $copy.Root
    }
    if ($r.After) { $arguments.AfterSeek = $r.After }
    if ($r.Dll) { $arguments.Dll = (Resolve-Path $r.Dll).Path }
    if ($r.History) { $arguments.HistoryFile = (Resolve-Path $r.History).Path }
    if ($r.HideField) { $arguments.HideField = $r.HideField }
    if ($r.GameArgs) { $arguments.GameArgs = [string[]]@($r.GameArgs | ForEach-Object { $_ }) }
    if ($r.Drawn) { $arguments.DrawnLog = $true }
    if ($r.Actions) { $arguments.MoreActions = @($r.Actions | ForEach-Object { $_ }) }
    [pscustomobject]@{ Name = $r.Name; Seconds = ($seconds + $launchSeconds) * $segments.Count; Arguments = $arguments }
}
"test copy: $($copy.Root)"
"checks: $(@($plans).Count), about $([math]::Ceiling(($plans | Measure-Object Seconds -Sum).Sum / 60)) min"
if ($DryRun) {
    foreach ($p in $plans) {
        "$($p.Name): $validate $(($p.Arguments.Keys | ForEach-Object { "-$_ $($p.Arguments[$_] -join ',')" }) -join ' ')"
    }
    exit 0
}

Assert-NoCs2
$store = Join-Path $OutDir 'steamcfg-backup'
if (-not (Invoke-SteamCfg backup $store)) { throw 'Steam cfg backup failed' }
$startedSteam = $false
$failed = @()
try {
    $startedSteam = Start-SteamIfNeeded
    foreach ($p in $plans) {
        "===== $($p.Name) $(Get-Date -Format HH:mm:ss)"
        $log = Join-Path $OutDir "$($p.Name).run.log"
        $summary = Join-Path $p.Arguments.OutDir 'summary.json'
        $started = Get-Date
        $arguments = $p.Arguments
        $global:LASTEXITCODE = 0
        try {
            & $validate @arguments *>&1 | Out-File -Encoding utf8 $log
            $code = $LASTEXITCODE
        } catch {
            "ERROR: $_" | Out-File -Append -Encoding utf8 $log
            $code = 1
        }
        if ($code) { $failed += $p.Name }
        "exit $code"
        if ((Test-Path $summary) -and (Get-Item $summary).LastWriteTime -gt $started) {
            "verdict: $((Get-Content $summary -Raw | ConvertFrom-Json).verdict) ($(Join-Path $p.Arguments.OutDir 'report.txt'))"
        } else {
            Get-Content $log -Tail 10
        }
    }
} finally {
    try { Stop-Gracefully @(Get-TestCopyProcess $copy) | Out-Null } catch { Write-Host $_ }
    $cfgRestored = Invoke-SteamCfg restore $store
    if ($startedSteam) { Stop-Steam }
    $gameinfoSame = Test-Gameinfo $copy
    "failed checks: $(if ($failed) { $failed -join ', ' } else { 'none' })"
}
if ($failed -or -not $cfgRestored -or -not $gameinfoSame) { exit 1 }
