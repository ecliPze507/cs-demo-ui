<#
.SYNOPSIS
  End-to-end check of cs-demo-ui.exe on a SEPARATE copy of CS2, with posted mouse and keyboard input
  (tools\window_check.py): start, camera choice, Ctrl+O, waiting for FACEIT (a stand-in faceit.exe) and Cancel, the
  recent list, the results before CS2, a shot row that starts CS2 and one that jumps in it, carrying on when the block
  goes, a session with Details and Copy log, a second demo while busy,
  minimize on close, the Done screen, drag and drop, the menu's clean-up and About. Each step is timed from the input
  to the first frame that shows its result. Steam must be running; it moves the mouse, so leave the PC alone for
  about three minutes.

  LOCALAPPDATA points at a scratch folder; the Steam cfg is put back; gameinfo.gi must end byte-identical.

.EXAMPLE
  powershell -NoProfile -File tools\window_check.ps1 -Demo ..\demos\natus-vincere-vs-falcons-m2-mirage.dem `
    -Demo2 ..\demos\g2-vs-natus-vincere-m1-mirage.dem -Player 76561197989430253
#>
param(
    [Parameter(Mandatory)] [string]$Demo,
    [Parameter(Mandatory)] [string]$Demo2,
    # A SteamID64 in -Demo: the camera follows them and the summary is theirs.
    [Parameter(Mandatory)] [string]$Player,
    [string]$Out = '',
    [string]$GameRoot = ''
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
$copy = Get-TestCopy $GameRoot
if (-not $Out) { $Out = Join-Path $Repo 'out\window-check' }
$window = Join-Path $Repo 'out\launcher-Release\cs-demo-ui.exe'
$Demo = (Resolve-Path $Demo).Path
$Demo2 = (Resolve-Path $Demo2).Path
$pluginFolder = Join-Path $copy.Csgo $SessionFolder
$scratch = Join-Path ([IO.Path]::GetTempPath()) "cs-demo-ui-window-check-$PID"

Assert-NoCs2
if (Get-Process cs-demo-ui -ErrorAction SilentlyContinue) { throw 'Close cs-demo-ui.exe first' }
$baselineHash = (Get-FileHash $copy.Gameinfo).Hash
if (Test-Path $Out) { Remove-Item $Out -Recurse -Force }
New-Item -ItemType Directory -Force $Out, (Join-Path $scratch 'LocalAppData') | Out-Null
$cfgStore = Join-Path $scratch 'steamcfg-backup'
if (-not (Invoke-SteamCfg backup $cfgStore)) { throw 'Steam cfg backup failed' }
$saved = @{ LOCALAPPDATA = $env:LOCALAPPDATA }
$env:LOCALAPPDATA = Join-Path $scratch 'LocalAppData'
$env:HUD_DEV_LAUNCHER_ARGS = "--game `"$($copy.Root)`" -- -sw -width 1600 -height 900"
$env:HUD_DEV_WINDOW_DUMP = Join-Path $Out 'dump.tsv'
$code = 1
try {
    & python -I (Join-Path $PSScriptRoot 'window_check.py') --window $window --demo $Demo --demo2 $Demo2 `
        --player $Player --out $Out
    $code = $LASTEXITCODE
} finally {
    # CS2 closes, the launcher cleans up and ends, then the window goes. A leftover gets the launcher's --restore.
    # A launcher still waiting for the fake FACEIT is stopped first: once that goes, it would start CS2.
    if (-not @(Get-TestCopyProcess $copy)) {
        Get-Process cs-demo-ui, hud-launcher -ErrorAction SilentlyContinue | Stop-Process -Force
    }
    Get-Process faceit -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$Out*" } | Stop-Process -Force
    try { Stop-Gracefully @(Get-TestCopyProcess $copy) | Out-Null } catch { Write-Host $_ }
    $null = Wait-Until -Seconds 60 { -not (Get-Process hud-launcher -ErrorAction SilentlyContinue) }
    Get-Process cs-demo-ui, hud-launcher -ErrorAction SilentlyContinue | Stop-Process -Force
    if ((Test-Path $pluginFolder) -or ((Get-FileHash $copy.Gameinfo).Hash -ne $baselineHash)) {
        & (Join-Path $Repo 'out\launcher-Release\hud-launcher.exe') --restore --game $copy.Root
    }
    $env:LOCALAPPDATA = $saved.LOCALAPPDATA
    Remove-Item Env:HUD_DEV_LAUNCHER_ARGS, Env:HUD_DEV_WINDOW_DUMP -ErrorAction SilentlyContinue
    $cfgRestored = Invoke-SteamCfg restore $cfgStore
    if ($cfgRestored) { Remove-Item $scratch -Recurse -Force -ErrorAction SilentlyContinue }
    Remove-Item (Join-Path $Out 'fake-faceit'), (Join-Path $Out 'drag-source.ps1') -Recurse -Force -ErrorAction SilentlyContinue
}
$identical = (Get-FileHash $copy.Gameinfo).Hash -eq $baselineHash
"gameinfo.gi byte-identical: $identical; plugin folder gone: $(-not (Test-Path $pluginFolder)); Steam cfg restored: $cfgRestored"
"report: $(Join-Path $Out 'report.md')"
exit ($code + [int](-not $identical) + [int](Test-Path $pluginFolder) + [int](-not $cfgRestored))
