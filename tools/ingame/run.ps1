<#
.SYNOPSIS
  Runs a list of tools\validate.ps1 checks on the CS2 TEST COPY with everything around them handled: backs up the
  Steam account's cfg folder, starts Steam -silent if needed, runs each check, then closes the test copy, restores
  and checks the cfg folder, shuts Steam down if it started it, and checks gameinfo.gi.
  Only with the user's OK in chat for this run: it launches CS2.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\run.ps1 -Runs runs.json -OutDir ..\m4\<name> [-DryRun]

  runs.json, an array of checks (Demo: a path, or relative to <workspace>\demos; Segment: one tick:player):
    [ { "Name": "mm2-r10", "Demo": "shadow_1\\MM_2.dem", "Segment": "60555:3", "Seconds": 100 },
      { "Name": "mm1-4x", "Demo": "shadow_1\\MM_1.dem", "Segment": "97562:2", "Seconds": 35,
        "After": "demo_timescale 4", "Dll": "...\\server.dll", "History": "...\\MM_1.hudhist" } ]
  After, Dll and History are optional (validate.ps1 -AfterSeek, -Dll, -HistoryFile). Each check logs to
  <OutDir>\<Name>.run.log and its results go to <OutDir>\<Name>. -DryRun prints the plan and starts nothing.
  Keep a batch to about 10 minutes of play.
#>
param(
    [Parameter(Mandatory)] [string]$Runs,
    [Parameter(Mandatory)] [string]$OutDir,
    [string]$GameRoot = '',
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$GameRoot = Resolve-GameRoot $GameRoot
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
# PS 5.1's ConvertFrom-Json outputs a JSON array as one object: unroll it.
$list = @((Get-Content $Runs -Raw | ConvertFrom-Json) | ForEach-Object { $_ })
$validate = Join-Path $Repo 'tools\validate.ps1'

$plans = foreach ($r in $list) {
    if (-not $r.Name -or -not $r.Demo -or -not $r.Segment) { throw "each run needs Name, Demo and Segment: $r" }
    # powershell -File can't pass a list to validate.ps1's [string[]] -Segments: one segment per check.
    if ($r.Segment -match ',') { throw "$($r.Name): one tick:player per check; split it into several checks" }
    $seconds = if ($r.Seconds) { $r.Seconds } else { 120 }
    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $validate, '-Demo', (Resolve-Demo $r.Demo),
        '-OutDir', (Join-Path $OutDir $r.Name), '-Segments', $r.Segment, '-PlaySeconds', $seconds)
    if ($r.After) { $arguments += @('-AfterSeek', $r.After) }
    if ($r.Dll) { $arguments += @('-Dll', (Resolve-Path $r.Dll).Path) }
    if ($r.History) { $arguments += @('-HistoryFile', (Resolve-Path $r.History).Path) }
    [pscustomobject]@{ Name = $r.Name; Seconds = $seconds; Arguments = $arguments }
}
"test copy: $GameRoot"
"checks: $(@($plans).Count), about $([math]::Ceiling((($plans | Measure-Object Seconds -Sum).Sum + 40 * @($plans).Count) / 60)) min"
if ($DryRun) {
    foreach ($p in $plans) { "$($p.Name): powershell $($p.Arguments -join ' ')" }
    exit 0
}

Assert-NoCs2
$store = Join-Path $OutDir 'steamcfg-backup'
if (Invoke-SteamCfg backup $store) { throw 'Steam cfg backup failed' }
$startedSteam = $false
$failed = @()
try {
    $startedSteam = Start-SteamIfNeeded
    foreach ($p in $plans) {
        "===== $($p.Name) $(Get-Date -Format HH:mm:ss)"
        $log = Join-Path $OutDir "$($p.Name).run.log"
        $arguments = $p.Arguments
        & powershell @arguments *>&1 | Out-File -Encoding utf8 $log
        if ($LASTEXITCODE) { $failed += $p.Name }
        "exit $LASTEXITCODE"
        Select-String -Path $log -Pattern 'FAIL|PASS  |summary:|NOT RESTORED|refuse' | Select-Object -First 80 |
            ForEach-Object { $_.Line }
    }
} finally {
    Stop-TestCopy $GameRoot
    $restore = Invoke-SteamCfg restore $store
    if ($restore) { 'STEAM CFG NOT RESTORED: run tools\ingame\steamcfg.ps1 -Mode restore -Store ' + $store }
    if ($startedSteam) { Stop-Steam }
    Test-Gameinfo $GameRoot
    "failed checks: $(if ($failed) { $failed -join ', ' } else { 'none' })"
}
if ($failed) { exit 1 }
