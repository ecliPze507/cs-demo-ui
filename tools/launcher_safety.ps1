<#
.SYNOPSIS
  Launcher safety tests on a SEPARATE copy of CS2 with a real demo. Steam must be running.

  S3  normal session: nothing is left and gameinfo.gi is byte-identical.
  S1a CS2 killed while loading: the launcher still cleans up.
  S1b launcher and CS2 killed while loading: the next launcher start sweeps the leftovers.
  S2  gameinfo.gi changed while the game runs: only cs-demo-ui's line is removed.
  S2b gameinfo.gi changed after S1b: the sweep removes only the session line.
  R1  a startmovie recording in the plugin folder is moved out before the folder goes.

  LOCALAPPDATA points at a scratch folder. A failed Steam cfg restore fails the run.
  -Events runs the launcher as cs-demo-ui.exe does (--events --wait) and checks that every line has a kind.

.EXAMPLE
  powershell -NoProfile -File tools\launcher_safety.ps1 -Demo ..\demos\match.dem
#>
param(
    [Parameter(Mandatory)] [string]$Demo,
    [string]$GameRoot = '',
    [string]$Launcher = '',
    [int]$TimeoutSeconds = 120,
    [switch]$Events
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
$copy = Get-TestCopy $GameRoot
if (-not $Launcher) { $Launcher = Join-Path $Repo 'out\launcher-Release\hud-launcher.exe' }
$Launcher = (Resolve-Path $Launcher).Path
$Demo = (Resolve-Path $Demo).Path
$gameinfo = $copy.Gameinfo
$pluginFolder = Join-Path $copy.Csgo $SessionFolder
$log = $copy.Log
$scratch = Join-Path ([IO.Path]::GetTempPath()) "cs-demo-ui-safety-$PID"
$journals = Join-Path $scratch "LocalAppData\$JournalFolder"
$gameArgs = @('--', '-sw', '-width', '1280', '-height', '720')
$modeArgs = if ($Events) { @('--events', '--wait') } else { @() }
$steamUpdate = [Text.Encoding]::ASCII.GetBytes("// simulated Steam update (S2)`r`n")

Assert-NoCs2
$baseline = [IO.File]::ReadAllBytes($gameinfo)
$baselineHash = (Get-FileHash $gameinfo).Hash
if ([Text.Encoding]::ASCII.GetString($baseline) -match 'cs-demo-ui|csgo/csdm' -or (Test-Path $pluginFolder)) {
    throw 'Leftovers in the test copy; run hud-launcher --restore --game <copy> first'
}

function Quote([string]$text) { '"' + $text + '"' }

function Get-State {
    $bytes = [IO.File]::ReadAllBytes($gameinfo)
    [pscustomobject]@{
        Line     = [Text.Encoding]::ASCII.GetString($bytes) -match [regex]::Escape($SessionMarker)
        Folder   = Test-Path $pluginFolder
        Journals = @(Get-ChildItem $journals -Filter *.journal -ErrorAction SilentlyContinue).Count
        Bytes    = $bytes
    }
}

function Test-Bytes([byte[]]$a, [byte[]]$b) {
    if ($a.Length -ne $b.Length) { return $false }
    for ($i = 0; $i -lt $a.Length; $i++) { if ($a[$i] -ne $b[$i]) { return $false } }
    return $true
}

function Start-Launcher([string[]]$arguments) {
    $out = [IO.Path]::GetTempFileName()
    $emptyStdin = [IO.Path]::GetTempFileName()
    $process = Start-Process -FilePath $Launcher -ArgumentList $arguments -PassThru -NoNewWindow `
        -RedirectStandardOutput $out -RedirectStandardInput $emptyStdin
    $null = $process.Handle  # else ExitCode reads empty after exit
    [pscustomobject]@{ Process = $process; Out = $out; In = $emptyStdin }
}

function Wait-Launcher($run, [int]$seconds = $TimeoutSeconds) {
    if (-not $run.Process.WaitForExit($seconds * 1000)) {
        Stop-Process -Id $run.Process.Id -Force
        $run.Process.WaitForExit()
    }
    $text = Get-Content $run.Out -Raw
    Remove-Item $run.Out, $run.In -ErrorAction SilentlyContinue
    if ($Events) {
        $untagged = @(($text -split "`r?`n") | Where-Object { $_ -and $_ -notmatch '^[a-z-]+\t' })
        if ($untagged.Count) { throw "Lines without a kind in --events mode:`n$($untagged -join "`n")" }
    }
    [pscustomobject]@{ Code = $run.Process.ExitCode; Output = $text }
}

function Wait-Cs2 {
    $found = Wait-Until -Seconds 30 -PollMilliseconds 20 { Get-TestCopyProcess $copy }
    if (-not $found) { throw 'CS2 did not start' }
    $found
}

function Wait-Cs2Exit {
    if (-not (Wait-Until -Seconds 30 -PollMilliseconds 200 { -not (Get-TestCopyProcess $copy) })) { throw 'CS2 still runs 30 s after a kill' }
}

function Wait-Log([string]$pattern, [int]$seconds = $TimeoutSeconds) {
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $deadline) {
        if ((Test-Path $log) -and ((Get-Content $log -Raw -ErrorAction SilentlyContinue) -match $pattern)) { return $true }
        if (-not (Get-TestCopyProcess $copy)) { return $false }
        Start-Sleep -Milliseconds 250
    }
    return $false
}

function Restore-Baseline {
    [IO.File]::WriteAllBytes($gameinfo, $baseline)
    if ((Get-FileHash $gameinfo).Hash -ne $baselineHash) { throw 'Could not restore the baseline gameinfo.gi' }
}

$results = @()
function Add-Result([string]$test, [bool]$pass, [string]$detail) {
    $script:results += [pscustomobject]@{ Test = $test; Pass = $pass; Detail = $detail }
    "{0,-4} {1}  {2}" -f $test, $(if ($pass) { 'PASS' } else { 'FAIL' }), $detail
}

$launchArgs = $modeArgs + @('--game', (Quote $copy.Root), (Quote $Demo)) + $gameArgs
$realLocalAppData = $env:LOCALAPPDATA
New-Item -ItemType Directory -Force (Join-Path $scratch 'LocalAppData') | Out-Null
$cfgStore = Join-Path $scratch 'steamcfg-backup'
if (-not (Invoke-SteamCfg backup $cfgStore)) { throw 'Steam cfg backup failed' }
$env:LOCALAPPDATA = Join-Path $scratch 'LocalAppData'
try {
    Remove-Item $log -ErrorAction SilentlyContinue
    $env:HUD_DEV_EXEC = 'quit'
    $run = Start-Launcher $launchArgs
    $result = Wait-Launcher $run
    Remove-Item Env:HUD_DEV_EXEC
    $state = Get-State
    $logText = if (Test-Path $log) { Get-Content $log -Raw } else { '' }
    $earlyRemoval = $logText -match $LogLines.SessionLineRemoved
    $pass = $result.Code -eq 0 -and -not $state.Line -and -not $state.Folder -and $state.Journals -eq 0 -and (Test-Bytes $state.Bytes $baseline)
    Add-Result 'S3' $pass "exit $($result.Code); hooked=$($logText -match $LogLines.Hooked); plugin removed the line in Connect=$earlyRemoval; byte-identical=$(Test-Bytes $state.Bytes $baseline)"
    if (-not $pass) { $result.Output }

    $run = Start-Launcher $launchArgs
    $cs2 = Wait-Cs2
    $cs2 | Stop-Process -Force
    $result = Wait-Launcher $run
    $state = Get-State
    $pass = $result.Code -eq 0 -and -not $state.Line -and -not $state.Folder -and $state.Journals -eq 0 -and (Test-Bytes $state.Bytes $baseline)
    Add-Result 'S1a' $pass "exit $($result.Code); byte-identical=$(Test-Bytes $state.Bytes $baseline)"
    if (-not $pass) { $result.Output }

    $run = Start-Launcher $launchArgs
    $cs2 = Wait-Cs2
    Stop-Process -Id $run.Process.Id -Force
    $cs2 | Stop-Process -Force
    $null = Wait-Launcher $run 10
    Wait-Cs2Exit
    $left = Get-State
    [IO.File]::WriteAllBytes($gameinfo, $left.Bytes + $steamUpdate)
    $result = Wait-Launcher (Start-Launcher ($modeArgs + @('--game', (Quote $copy.Root), 'not-there.dem')))
    $state = Get-State
    $swept = $result.Output -match $LogLines.Swept
    $pass = $left.Folder -and $left.Journals -eq 1 -and $swept -and -not $state.Line -and -not $state.Folder -and $state.Journals -eq 0
    Add-Result 'S1b' $pass "left behind: line=$($left.Line) folder=$($left.Folder) journals=$($left.Journals); next start swept=$swept"
    if (-not $pass) { $result.Output }
    $pass = $left.Line -and -not $state.Line -and (Test-Bytes $state.Bytes ($baseline + $steamUpdate))
    Add-Result 'S2b' $pass "line was still there=$($left.Line); only it was removed=$(Test-Bytes $state.Bytes ($baseline + $steamUpdate))"
    Restore-Baseline

    Remove-Item $log -ErrorAction SilentlyContinue
    $run = Start-Launcher $launchArgs
    $null = Wait-Cs2
    $hooked = Wait-Log $LogLines.Hooked
    [IO.File]::WriteAllBytes($gameinfo, [IO.File]::ReadAllBytes($gameinfo) + $steamUpdate)
    Get-TestCopyProcess $copy | Stop-Process -Force
    $result = Wait-Launcher $run
    $state = Get-State
    $noted = $result.Output -match $LogLines.GameinfoChanged
    $pass = $hooked -and $result.Code -eq 0 -and $noted -and -not $state.Line -and -not $state.Folder -and $state.Journals -eq 0 -and (Test-Bytes $state.Bytes ($baseline + $steamUpdate))
    Add-Result 'S2' $pass "exit $($result.Code); hooked=$hooked; change noted=$noted; change kept, nothing else left=$(Test-Bytes $state.Bytes ($baseline + $steamUpdate))"
    if (-not $pass) { $result.Output }
    Restore-Baseline

    $ini = Join-Path (Split-Path $Launcher) 'hud-launcher.ini'
    $iniBefore = if (Test-Path $ini) { [IO.File]::ReadAllBytes($ini) } else { $null }
    $recordings = Join-Path $scratch 'recordings'
    [IO.File]::WriteAllText($ini, "recordings = $recordings`r`n")
    try {
        Remove-Item $log -ErrorAction SilentlyContinue
        $env:HUD_DEV_EXEC = 'startmovie r1test jpg'
        $run = Start-Launcher $launchArgs
        $null = Wait-Cs2
        $recording = Wait-Log "$($LogLines.CommandRan)startmovie"
        Start-Sleep -Seconds 5
        Get-TestCopyProcess $copy | Stop-Process -Force
        $result = Wait-Launcher $run
        Remove-Item Env:HUD_DEV_EXEC
        $state = Get-State
        $frames = @(Get-ChildItem $recordings -Recurse -Filter 'r1test*.jpg' -ErrorAction SilentlyContinue).Count
        $saidSaved = $result.Output -match $LogLines.RecordingSaved
        $pass = $recording -and $result.Code -eq 0 -and $frames -gt 0 -and $saidSaved -and -not $state.Line -and
            -not $state.Folder -and $state.Journals -eq 0 -and (Test-Bytes $state.Bytes $baseline)
        Add-Result 'R1' $pass "exit $($result.Code); recording started=$recording; frames saved=$frames; folder removed=$(-not $state.Folder); byte-identical=$(Test-Bytes $state.Bytes $baseline)"
        if (-not $pass) { $result.Output }
    } finally {
        Remove-Item Env:HUD_DEV_EXEC -ErrorAction SilentlyContinue
        if ($null -eq $iniBefore) { Remove-Item $ini -ErrorAction SilentlyContinue } else { [IO.File]::WriteAllBytes($ini, $iniBefore) }
    }
} finally {
    $env:LOCALAPPDATA = $realLocalAppData
    try { Stop-Gracefully @(Get-TestCopyProcess $copy) | Out-Null } catch { Write-Host $_ }
    if ($run -and -not $run.Process.HasExited) { try { $null = Wait-Launcher $run 30 } catch { Write-Host $_ } }
    $cfgRestored = Invoke-SteamCfg restore $cfgStore
    if ($cfgRestored) { Remove-Item $scratch -Recurse -Force -ErrorAction SilentlyContinue }
    if (Test-Bytes ([IO.File]::ReadAllBytes($gameinfo)) ($baseline + $steamUpdate)) { Restore-Baseline }
}

''
$failed = @($results | Where-Object { -not $_.Pass }).Count
"$($results.Count - $failed) of $($results.Count) passed; gameinfo.gi back to baseline: $((Get-FileHash $gameinfo).Hash -eq $baselineHash); Steam cfg restored: $cfgRestored"
exit ($failed + [int](-not $cfgRestored))
