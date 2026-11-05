<#
.SYNOPSIS
  Dev-only test bench: installs a locally built plugin into a SEPARATE copy of CS2, plays a demo with -insecure,
  reads the plugin log, then removes everything and checks gameinfo.gi is byte-identical to before.

  Stand-in until the real launcher (M5). It refuses to run against Steam's own install folder.

  Runs turn off CS2's sleep while its window isn't focused (engine_no_focus_sleep, 20 ms a frame by default), which
  held runs at about 35 fps whenever another window had focus. The setting is saved in the Steam account's
  cs2_machine_convars.vcfg, which the main install shares, so the original value is noted before each run and put
  back once the game has closed (also by -CleanupOnly). So is fps_max, which a launch option like +fps_max 40 saves
  there as well.

.EXAMPLE
  powershell -NoProfile -File tools\testbench.ps1 -Flavour upstream -Demo C:\demos\match.dem -KeepRunning
  powershell -NoProfile -File tools\testbench.ps1 -Flavour hud -Demo C:\demos\match.dem -Runs 20
#>
param(
    [ValidateSet('hud', 'upstream')] [string]$Flavour = 'hud',
    [Parameter(Mandatory)] [string]$Demo,
    # Default set below: under powershell -File (PS 5.1), $PSScriptRoot is empty in parameter defaults.
    [string]$GameRoot = '',
    [int]$Runs = 1,
    [int]$TimeoutSeconds = 120,
    # Leave the game running after the first run so a person can check the overlay; clean up with -CleanupOnly.
    [switch]$KeepRunning,
    [switch]$CleanupOnly,
    # Turn the buttons overlay on through the plugin's settings file in the copy, since the developer console may be
    # off (con_enable lives in Steam's per-account config, shared with the main install, so don't change it).
    [switch]$ButtonsOverlay,
    # HUD build only: write hud-ticks.csv (copied to testbench-runN.csv), keep playing this long after playback starts,
    # and run these console commands once the demo starts (e.g. "demo_gototick 20000;demo_timescale 2").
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
    # Ticks to write the whole graph on, to hud-graph.csv (HUD_DEV_GRAPH_DUMPS, e.g. "129780:8,130300:8"); the graph is
    # also written after every rebuild. -Csv only.
    [string]$GraphDumps = ''
)

$ErrorActionPreference = 'Stop'
if (-not $GameRoot) { $GameRoot = Join-Path $PSScriptRoot '..\..\cs2-test' }
$GameRoot = (Resolve-Path $GameRoot).Path
if ($GameRoot -match '\\steamapps\\common\\') { throw "Refusing to touch Steam's own install: $GameRoot" }

$exe = Join-Path $GameRoot 'game\bin\win64\cs2.exe'
$csgo = Join-Path $GameRoot 'game\csgo'
$gameinfo = Join-Path $csgo 'gameinfo.gi'
$pluginFolder = Join-Path $csgo 'csdm'
$log = Join-Path $GameRoot 'game\bin\win64\csdm.log'
$dll = if ($Dll) { $Dll } else { Join-Path $PSScriptRoot "..\out\plugin-$Flavour-Release\server.dll" }
$stateFile = Join-Path $GameRoot 'testbench-state.txt'
$focusStateFile = Join-Path $GameRoot 'testbench-focus-sleep.txt'

# The Steam account's machine convars, shared with the main install (see .SYNOPSIS).
function Get-MachineConvarFiles {
    $steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    if (-not $steam) { $steam = Join-Path ${env:ProgramFiles(x86)} 'Steam' }
    @(Get-ChildItem (Join-Path $steam 'userdata\*\730\local\cfg\cs2_machine_convars.vcfg') -ErrorAction SilentlyContinue)
}

# The machine convars a run can change in the shared file: the focus sleep it turns off, and fps_max, which a launch
# option such as +fps_max 40 writes there too (it capped the main install at 40 until restored, 4 Nov 2026).
$guardedConvars = @('engine_no_focus_sleep', 'fps_max')

function Get-ConvarPattern([string]$name) { "(`"$([regex]::Escape($name))`"\s+`")([^`"]*)(`")" }

# Notes each file's guarded convars, unless a previous run's note is still there (it never got to restore).
function Save-FocusSleep {
    if (Test-Path $focusStateFile) { return }
    $lines = foreach ($file in Get-MachineConvarFiles) {
        $text = [IO.File]::ReadAllText($file.FullName)
        foreach ($name in $guardedConvars) {
            $m = [regex]::Match($text, (Get-ConvarPattern $name))
            if ($m.Success) { "$($file.FullName)`t$name`t$($m.Groups[2].Value)" }
        }
    }
    Set-Content -Path $focusStateFile -Value @($lines) -Encoding UTF8
}

# Puts the noted values back; the game must be closed (it writes the file when it exits).
function Restore-FocusSleep {
    if (-not (Test-Path $focusStateFile)) { return $true }
    $ok = $true
    foreach ($line in Get-Content $focusStateFile -Encoding UTF8) {
        if (-not $line) { continue }
        $parts = $line -split "`t"
        # Notes from before fps_max was guarded have no name: the focus sleep.
        if ($parts.Count -eq 2) { $parts = @($parts[0], 'engine_no_focus_sleep', $parts[1]) }
        $path, $name, $value = $parts
        if (-not (Test-Path $path)) { continue }
        $pattern = Get-ConvarPattern $name
        $bytes = [IO.File]::ReadAllBytes($path)
        $hasBom = $bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF
        $text = [IO.File]::ReadAllText($path)
        $m = [regex]::Match($text, $pattern)
        if (-not $m.Success -or $m.Groups[2].Value -eq $value) { continue }
        $text = $text.Substring(0, $m.Groups[2].Index) + $value + $text.Substring($m.Groups[2].Index + $m.Groups[2].Length)
        [IO.File]::WriteAllText($path, $text, (New-Object Text.UTF8Encoding($hasBom)))
        $ok = $ok -and ([regex]::Match([IO.File]::ReadAllText($path), $pattern).Groups[2].Value -eq $value)
    }
    if ($ok) { Remove-Item $focusStateFile -Confirm:$false }
    return $ok
}

function Get-TestCs2 { Get-CimInstance Win32_Process -Filter "Name='cs2.exe'" | Where-Object { $_.ExecutablePath -like "$GameRoot\*" } }

function Remove-Plugin([string]$expectedHash) {
    foreach ($p in Get-TestCs2) { Stop-Process -Id $p.ProcessId -Confirm:$false }
    $deadline = (Get-Date).AddSeconds(60)
    while ((Get-TestCs2) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 500 }
    # The DLL can stay locked briefly after exit (#1458), so retry the delete.
    while ((Test-Path $pluginFolder) -and (Get-Date) -lt $deadline) {
        try { Remove-Item $pluginFolder -Recurse -Force -Confirm:$false } catch { Start-Sleep -Milliseconds 500 }
    }
    if (Test-Path "$gameinfo.backup") {
        Copy-Item "$gameinfo.backup" $gameinfo -Force
        Remove-Item "$gameinfo.backup" -Force -Confirm:$false
    }
    $clean = -not (Test-Path $pluginFolder) -and -not (Select-String -Path $gameinfo -Pattern 'csgo/csdm' -Quiet)
    if ($expectedHash) { $clean = $clean -and ((Get-FileHash $gameinfo).Hash -eq $expectedHash) }
    $clean = (Restore-FocusSleep) -and $clean
    return $clean
}

if ($CleanupOnly) {
    $expected = if (Test-Path $stateFile) { Get-Content $stateFile } else { $null }
    $ok = Remove-Plugin $expected
    if (Test-Path $stateFile) { Remove-Item $stateFile -Confirm:$false }
    "clean: $ok"
    exit ([int](-not $ok))
}

if (-not (Test-Path $exe)) { throw "cs2.exe not found under $GameRoot" }
if (-not (Test-Path $dll)) { throw "Build $dll first" }
if (Get-Process cs2 -ErrorAction SilentlyContinue) { throw 'CS2 is already running; close it first' }
if (Get-Process faceitservice, faceit -ErrorAction SilentlyContinue) { throw 'FACEIT AC is running' }
if (-not (Get-Process steam -ErrorAction SilentlyContinue)) { throw 'Steam must be running' }
$Demo = (Resolve-Path $Demo).Path

if ($ButtonsOverlay) {
    $settingsPath = Join-Path $csgo 'cfg\csdm_settings.json'
    $settings = if (Test-Path $settingsPath) { Get-Content $settingsPath -Raw | ConvertFrom-Json } else { New-Object psobject }
    $settings | Add-Member -NotePropertyName csdm_buttons_overlay -NotePropertyValue $true -Force
    [IO.File]::WriteAllText($settingsPath, ($settings | ConvertTo-Json), (New-Object Text.UTF8Encoding($false)))
}

$results = @()
for ($run = 1; $run -le $Runs; $run++) {
    if ((Test-Path $pluginFolder) -or (Select-String -Path $gameinfo -Pattern 'csgo/csdm' -Quiet)) { throw 'Leftovers from a previous run; use -CleanupOnly' }
    $originalHash = (Get-FileHash $gameinfo).Hash
    Set-Content -Path $stateFile -Value $originalHash
    Save-FocusSleep

    # Install like CSDM does: plugin folder plus one search-path line, with a backup the plugin restores in Connect.
    New-Item -ItemType Directory -Force (Join-Path $pluginFolder 'bin') | Out-Null
    Copy-Item $dll (Join-Path $pluginFolder 'bin\server.dll')
    Copy-Item $gameinfo "$gameinfo.backup"
    $raw = [IO.File]::ReadAllText($gameinfo)
    $m = [regex]::Match($raw, '(?m)^([ \t]*)Game\tcsgo\r?$')
    if (-not $m.Success) { throw 'Game csgo line not found in gameinfo.gi' }
    [IO.File]::WriteAllText($gameinfo, $raw.Insert($m.Index, "$($m.Groups[1].Value)Game`tcsgo/csdm`r`n"), (New-Object Text.UTF8Encoding($false)))
    Remove-Item $log -ErrorAction SilentlyContinue

    $csvPath = Join-Path (Split-Path $exe) 'hud-ticks.csv'
    $probePath = Join-Path (Split-Path $exe) 'hud-players.csv'
    $framesPath = Join-Path (Split-Path $exe) 'hud-frames.csv'
    $undrawnPath = Join-Path (Split-Path $exe) 'hud-undrawn.csv'
    $shotsPath = Join-Path (Split-Path $exe) 'hud-shots.csv'
    $graphPath = Join-Path (Split-Path $exe) 'hud-graph.csv'
    Remove-Item $csvPath, $probePath, $framesPath, $undrawnPath, $shotsPath, $graphPath -ErrorAction SilentlyContinue
    # Inherited by the game process only for this launch.
    $env:HUD_CSV = if ($Csv) { '1' } else { '' }
    $env:HUD_DEV_EXEC = $Exec
    $env:HUD_DEV_FORCE_DELTA = if ($ForceDelta) { '1' } else { '' }
    $env:HUD_DEV_FORCE_GROUND_UNKNOWN = if ($ForceGroundUnknown) { '1' } else { '' }
    $env:HUD_DEV_HIDE_FIELD = $HideField
    $env:HUD_FOLLOW_PLAYER = $FollowPlayer
    $env:HUD_HISTORY_FILE = if ($HistoryFile) { (Resolve-Path $HistoryFile).Path } else { '' }
    $env:HUD_DEV_GRAPH_DUMPS = $GraphDumps

    $start = Get-Date
    Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -ArgumentList (@('-insecure', '-novid', '-sw', '-width', "$Width", '-height', "$Height", '+engine_no_focus_sleep', '0') + $GameArgs + @('+playdemo', "`"$Demo`""))
    Start-Sleep 3
    $proc = Get-TestCs2 | Select-Object -First 1
    if (-not $proc -or $proc.CommandLine -notmatch '(^|\s)-insecure(\s|$)') {
        Remove-Plugin $originalHash | Out-Null
        throw 'CS2 did not start from the copy with -insecure'
    }

    $hooked = $null; $started = $null; $firstFrame = $false
    while (((Get-Date) - $start).TotalSeconds -lt $TimeoutSeconds -and (Get-TestCs2)) {
        if (Test-Path $log) {
            $text = Get-Content $log -Raw
            if (-not $firstFrame -and $text -match 'First hooked frame') { $firstFrame = $true }
            if (-not $hooked -and $text -match 'Hooked FrameStageNotify') { $hooked = [int]((Get-Date) - $start).TotalSeconds }
            if (-not $started -and $text -match 'Demo playback started') { $started = [int]((Get-Date) - $start).TotalSeconds }
            if ($hooked -and $started) { break }
        }
        Start-Sleep -Milliseconds 500
    }
    Remove-Item Env:HUD_CSV, Env:HUD_DEV_EXEC, Env:HUD_DEV_FORCE_DELTA, Env:HUD_DEV_FORCE_GROUND_UNKNOWN, Env:HUD_DEV_HIDE_FIELD, Env:HUD_FOLLOW_PLAYER, Env:HUD_HISTORY_FILE, Env:HUD_DEV_GRAPH_DUMPS -ErrorAction SilentlyContinue
    if ($PlaySeconds -gt 0 -and $started) {
        $until = (Get-Date).AddSeconds($PlaySeconds)
        while ((Get-Date) -lt $until -and (Get-TestCs2)) { Start-Sleep 1 }
    }
    $alive = [bool](Get-TestCs2)
    Copy-Item $log (Join-Path $GameRoot "testbench-run$run.log") -ErrorAction SilentlyContinue

    if ($KeepRunning -and $run -eq 1) {
        "run $run`: hooked=$([bool]$hooked) firstFrame=$firstFrame after=${hooked}s playback=$([bool]$started) alive=$alive (left running; clean up with -CleanupOnly)"
        exit 0
    }

    $clean = Remove-Plugin $originalHash
    Remove-Item $stateFile -Confirm:$false
    # The CSV is complete only once the game is closed (it flushes every 32 rows).
    if (Test-Path $csvPath) { Move-Item $csvPath (Join-Path $GameRoot "testbench-run$run.csv") -Force }
    if (Test-Path $probePath) { Move-Item $probePath (Join-Path $GameRoot "testbench-run$run-players.csv") -Force }
    # Slow motion only (measurement spec G4).
    if (Test-Path $framesPath) { Move-Item $framesPath (Join-Path $GameRoot "testbench-run$run-frames.csv") -Force }
    if (Test-Path $undrawnPath) { Move-Item $undrawnPath (Join-Path $GameRoot "testbench-run$run-undrawn.csv") -Force }
    if (Test-Path $shotsPath) { Move-Item $shotsPath (Join-Path $GameRoot "testbench-run$run-shots.csv") -Force }
    if (Test-Path $graphPath) { Move-Item $graphPath (Join-Path $GameRoot "testbench-run$run-graph.csv") -Force }
    $line = "run $run`: hooked=$([bool]$hooked) firstFrame=$firstFrame after=${hooked}s playback=$([bool]$started) alive=$alive clean=$clean"
    $line
    $results += [pscustomobject]@{ Hooked = [bool]$hooked; Played = [bool]$started; Alive = $alive; Clean = $clean }
    if (-not $clean) { throw 'Cleanup failed; stopping' }
}

"summary: $(@($results | Where-Object Hooked).Count) of $Runs hooked, $(@($results | Where-Object Played).Count) played the demo, $(@($results | Where-Object Alive).Count) still running at the end, all clean: $(-not ($results | Where-Object { -not $_.Clean }))"
