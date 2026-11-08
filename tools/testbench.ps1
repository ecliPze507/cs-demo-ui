<#
.SYNOPSIS
  Dev-only test bench: installs a locally built plugin into the CS2 test copy (a SEPARATE copy of CS2), plays a demo
  with -insecure, reads the plugin log, then closes the game, removes everything and checks gameinfo.gi is
  byte-identical to before. It refuses to run against Steam's own install folder.

  The HUD build is installed as hud-launcher installs it: csgo\cs_demo_ui and one gameinfo.gi line ending in
  "// cs-demo-ui session", which the plugin removes as it loads. The upstream build is installed as CS Demo Manager
  installs it: csgo\csdm, a "Game csgo/csdm" line and gameinfo.gi.backup, which its plugin restores as it loads.

  The game is closed through its window, so the HUD writes its last CSV rows, and killed only if it is still running
  30 s later. The run's logs then go to <GameRoot>\testbench-run<N>.csv, .players.csv, ..., .log (or -LogName).
  Exits 1 when a run's plugin didn't hook or the demo didn't play.

  Runs turn off CS2's sleep while its window isn't focused (engine_no_focus_sleep, 20 ms a frame by default), which
  held runs at about 35 fps whenever another window had focus. The Steam account's CS2 cfg folder keeps that setting,
  and the main install shares it, so it is backed up before each run and restored once the game has closed (also by
  -CleanupOnly).

.EXAMPLE
  powershell -NoProfile -File tools\testbench.ps1 -Flavour upstream -Demo C:\demos\match.dem -KeepRunning
  powershell -NoProfile -File tools\testbench.ps1 -Flavour hud -Demo C:\demos\match.dem -Runs 20
#>
param(
    [ValidateSet('hud', 'upstream')] [string]$Flavour = 'hud',
    [string]$Demo = '',
    [string]$GameRoot = '',
    [int]$Runs = 1,
    [int]$TimeoutSeconds = 120,
    # Leave the game running after the first run so a person can check the overlay; clean up with -CleanupOnly. Exits 1
    # unless the plugin hooked, the demo played and the game still runs.
    [switch]$KeepRunning,
    [switch]$CleanupOnly,
    # HUD build only: write the HUD's CSVs, keep playing this long after playback starts, and run these console
    # commands once the demo starts (e.g. "demo_gototick 20000;demo_timescale 2").
    [switch]$Csv,
    [int]$PlaySeconds = 0,
    [string]$Exec = '',
    # Hide the networked velocity from the speed tracker (test T2 on current demos); the CSV still logs it.
    [switch]$ForceDelta,
    # Reads every ground state as unknown (HUD_DEV_FORCE_GROUND_UNKNOWN=1), to see the panel say so (measurement spec G5).
    [switch]$ForceGroundUnknown,
    # Fields the schema lookup misses on purpose, as after a CS2 update that renamed them (HUD_DEV_HIDE_FIELD, e.g.
    # "m_flVelocityModifier" or "CCSPlayerPawn::m_bIsScoped,m_weaponMode"), to see what the panel says (hud_fields.h).
    [string]$HideField = '',
    # The player the launcher would follow (HUD_FOLLOW_PLAYER, a SteamID64), as hud-launcher passes it.
    [string]$FollowPlayer = '',
    [int]$Width = 1280,
    [int]$Height = 720,
    # Extra launch options, before +playdemo, e.g. '+cl_demo_predict','0' for test T3.
    [string[]]$GameArgs = @(),
    # Another plugin build than out\plugin-<Flavour>-Release, e.g. a released server.dll for a before/after comparison.
    [string]$Dll = '',
    # The history file (tools/history) the plugin fills the graph from after a seek, as the launcher passes it
    # (HUD_HISTORY_FILE). Without it, a seek only gets back what was watched.
    [string]$HistoryFile = '',
    # Where the panel's menu writes the kill sheet, as the launcher passes it (HUD_KILL_SHEET). Without it, the menu
    # can't write one.
    [string]$KillSheet = '',
    # Ticks to write the whole graph on, to hud-graph.csv (HUD_DEV_GRAPH_DUMPS, e.g. "129780:8,130300:8"); the graph is
    # also written after every rebuild. -Csv only.
    [string]$GraphDumps = '',
    # Writes hud-drawn.csv, a row per frame on the spectated player as it's about to be drawn (HUD_DEV_DRAWN=1). -Csv
    # only.
    [switch]$DrawnLog,
    # Where this run's logs go, as <LogName>.csv, <LogName>.players.csv, ..., <LogName>.log. -Runs 1 only.
    [string]$LogName = ''
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
$copy = Get-TestCopy $GameRoot
$pluginDll = Get-PluginDll $Dll $Flavour
$stateFile = Join-Path $copy.Root 'testbench-state.txt'
$cfgStore = Join-Path $copy.Root 'testbench-steamcfg'
$backup = "$($copy.Gameinfo).backup"
$folders = @((Join-Path $copy.Csgo $SessionFolder), (Join-Path $copy.Csgo 'csdm'))
$leftLine = "csgo/csdm|$([regex]::Escape($SessionMarker))"
# Latin-1 maps every byte to one character, so gameinfo.gi is written back byte for byte.
$bytesText = [Text.Encoding]::GetEncoding(28591)

function Install-Plugin {
    if ($Flavour -eq 'hud') {
        $folder, $line = $folders[0], "Game`tcsgo/$SessionFolder`t$SessionMarker testbench"
    } else {
        $folder, $line = $folders[1], "Game`tcsgo/csdm"
        Copy-Item $copy.Gameinfo $backup
    }
    New-Item -ItemType Directory -Force (Join-Path $folder 'bin') | Out-Null
    Copy-Item $pluginDll (Join-Path $folder 'bin\server.dll')
    # Above the "Game csgo" search path, with its indent and line end, so the plugin's folder is searched first.
    $raw = [IO.File]::ReadAllText($copy.Gameinfo, $bytesText)
    $m = [regex]::Match($raw, '(?m)^([ \t]*)Game\tcsgo(\r?)$')
    if (-not $m.Success) { throw 'Game csgo line not found in gameinfo.gi' }
    $raw = $raw.Insert($m.Index, "$($m.Groups[1].Value)$line$($m.Groups[2].Value)`n")
    [IO.File]::WriteAllText($copy.Gameinfo, $raw, $bytesText)
}

function Test-Leftovers {
    ($folders | Where-Object { Test-Path $_ }) -or (Test-Path $backup) -or (Test-Path $cfgStore) -or
        (Select-String -Path $copy.Gameinfo -Pattern $leftLine -Quiet)
}

# Closes the game, removes both kinds of install, restores the Steam cfg folder. Returns whether all is clean.
function Remove-Plugin([string]$expectedHash, [double]$closeSeconds = 30) {
    if (Stop-Gracefully @(Get-TestCopyProcess $copy) $closeSeconds) {
        Write-Host "CS2 was still running $closeSeconds s after being asked to close: killed"
    }
    # Windows can keep server.dll locked for a moment after CS2 exits.
    $null = Wait-Until -Seconds 30 -PollMilliseconds 500 {
        foreach ($folder in $folders) {
            if (Test-Path $folder) { try { Remove-Item $folder -Recurse -Force -Confirm:$false } catch {} }
        }
        -not ($folders | Where-Object { Test-Path $_ })
    }
    if (Test-Path $backup) {
        Copy-Item $backup $copy.Gameinfo -Force
        Remove-Item $backup -Force -Confirm:$false
    }
    # The HUD's line, if its plugin never loaded to remove it.
    $raw = [IO.File]::ReadAllText($copy.Gameinfo, $bytesText)
    $kept = [regex]::Replace($raw, "(?m)^[^\r\n]*$([regex]::Escape($SessionMarker))[^\r\n]*(\r?\n|$)", '')
    if ($kept -ne $raw) { [IO.File]::WriteAllText($copy.Gameinfo, $kept, $bytesText) }

    $clean = -not ($folders | Where-Object { Test-Path $_ }) -and -not (Test-Path $backup) -and
        -not (Select-String -Path $copy.Gameinfo -Pattern $leftLine -Quiet)
    if ($expectedHash) { $clean = $clean -and ((Get-FileHash $copy.Gameinfo).Hash -eq $expectedHash) }
    if (Test-Path $cfgStore) {
        $restored = -not (Sync-SteamCfg restore $cfgStore | Where-Object { -not $_.Identical })
        if ($restored) { Remove-Item $cfgStore -Recurse -Force -Confirm:$false }
        $clean = $clean -and $restored
    }
    $clean
}

if ($CleanupOnly) {
    $expected = if (Test-Path $stateFile) { Get-Content $stateFile } else { $null }
    $ok = Remove-Plugin $expected
    if (Test-Path $stateFile) { Remove-Item $stateFile -Confirm:$false }
    "clean: $ok"
    exit ([int](-not $ok))
}

if (-not $Demo) { throw '-Demo is needed, except with -CleanupOnly' }
if ($LogName -and $Runs -ne 1) { throw '-LogName names the logs of one run: use it with -Runs 1' }
if (-not (Test-Path $copy.Exe)) { throw "cs2.exe not found under $($copy.Root)" }
if (-not (Test-Path $pluginDll)) { throw "Build $pluginDll first" }
Assert-NoCs2
if (Get-Process faceitservice, faceit -ErrorAction SilentlyContinue) { throw 'FACEIT AC is running' }
if (-not (Get-Process steam -ErrorAction SilentlyContinue)) { throw 'Steam must be running' }
$Demo = (Resolve-Path $Demo).Path

# What the plugin reads from its environment (hud_*.cpp, shared/hud_contract.h; tools/test_names_in_sync.py checks the
# list). CS2 inherits them from this launch only; an empty value unsets one, so none comes in from the shell.
$hudEnv = [ordered]@{
    HUD_CSV                      = if ($Csv) { '1' } else { '' }
    HUD_DEV_EXEC                 = $Exec
    HUD_DEV_FORCE_DELTA          = if ($ForceDelta) { '1' } else { '' }
    HUD_DEV_FORCE_GROUND_UNKNOWN = if ($ForceGroundUnknown) { '1' } else { '' }
    HUD_DEV_HIDE_FIELD           = $HideField
    HUD_DEV_GRAPH_DUMPS          = $GraphDumps
    HUD_DEV_DRAWN                = if ($DrawnLog) { '1' } else { '' }
    HUD_FOLLOW_PLAYER            = $FollowPlayer
    HUD_HISTORY_FILE             = if ($HistoryFile) { (Resolve-Path $HistoryFile).Path } else { '' }
    HUD_KILL_SHEET               = if ($KillSheet) { Get-FullPath $KillSheet } else { '' }
}

$results = @()
for ($run = 1; $run -le $Runs; $run++) {
    if (Test-Leftovers) { throw 'Leftovers from a previous run; use -CleanupOnly' }
    $originalHash = (Get-FileHash $copy.Gameinfo).Hash
    Set-Content -Path $stateFile -Value $originalHash
    $null = Sync-SteamCfg backup $cfgStore
    Install-Plugin
    Remove-HudLogs $copy
    foreach ($name in $hudEnv.Keys) { [Environment]::SetEnvironmentVariable($name, $hudEnv[$name]) }

    $start = Get-Date
    Start-Process -FilePath $copy.Exe -WorkingDirectory $copy.Bin -ArgumentList (@('-insecure', '-novid', '-sw', '-width', "$Width", '-height', "$Height", '+engine_no_focus_sleep', '0') + $GameArgs + @('+playdemo', "`"$Demo`""))
    $proc = Wait-Until -Seconds 30 { Get-TestCopyProcess $copy | Select-Object -First 1 }
    $commandLine = if ($proc) { (Get-CimInstance Win32_Process -Filter "ProcessId=$($proc.Id)").CommandLine } else { '' }
    if ($commandLine -notmatch '(^|\s)-insecure(\s|$)') {
        Remove-Plugin $originalHash 0 | Out-Null
        throw 'CS2 did not start from the copy with -insecure'
    }

    $hooked = $null; $started = $null; $firstFrame = $false
    while (((Get-Date) - $start).TotalSeconds -lt $TimeoutSeconds -and (Get-TestCopyProcess $copy)) {
        if (Test-Path $copy.Log) {
            $text = Get-Content $copy.Log -Raw
            if (-not $firstFrame -and $text -match $LogLines.FirstFrame) { $firstFrame = $true }
            if (-not $hooked -and $text -match $LogLines.Hooked) { $hooked = [int]((Get-Date) - $start).TotalSeconds }
            if (-not $started -and $text -match $LogLines.PlaybackStarted) { $started = [int]((Get-Date) - $start).TotalSeconds }
            if ($hooked -and $started) { break }
        }
        Start-Sleep -Milliseconds 500
    }
    foreach ($name in $hudEnv.Keys) { [Environment]::SetEnvironmentVariable($name, $null) }
    if ($PlaySeconds -gt 0 -and $started) {
        $null = Wait-Until -Seconds $PlaySeconds -PollMilliseconds 1000 { -not (Get-TestCopyProcess $copy) }
    }
    $alive = [bool](Get-TestCopyProcess $copy)

    if ($KeepRunning -and $run -eq 1) {
        "run $run`: hooked=$([bool]$hooked) firstFrame=$firstFrame after=${hooked}s playback=$([bool]$started) alive=$alive (left running; clean up with -CleanupOnly)"
        exit ([int](-not ($hooked -and $started -and $alive)))
    }

    $clean = Remove-Plugin $originalHash
    Remove-Item $stateFile -Confirm:$false
    Move-HudLogs $copy -Prefix $(if ($LogName) { Get-FullPath $LogName } else { Join-Path $copy.Root "testbench-run$run" })
    "run $run`: hooked=$([bool]$hooked) firstFrame=$firstFrame after=${hooked}s playback=$([bool]$started) alive=$alive clean=$clean"
    $results += [pscustomobject]@{ Hooked = [bool]$hooked; Played = [bool]$started; Alive = $alive; Clean = $clean }
    if (-not $clean) { throw 'Cleanup failed; stopping' }
}

"summary: $(@($results | Where-Object Hooked).Count) of $Runs hooked, $(@($results | Where-Object Played).Count) played the demo, $(@($results | Where-Object Alive).Count) still running at the end, all clean: $(-not ($results | Where-Object { -not $_.Clean }))"
exit ([int][bool]($results | Where-Object { -not ($_.Hooked -and $_.Played) }))
