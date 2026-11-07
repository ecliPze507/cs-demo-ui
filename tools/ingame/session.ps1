<#
.SYNOPSIS
  A CS2 TEST COPY session driven by scripted input (drive.py) for screenshots and UX checks, with the Steam cfg folder
  and the copy's csdm_settings.json put back afterwards.
  Only with the user's OK in chat for this run: it launches CS2 and, with -Mode steps, moves the mouse in its window.

    $s = 'powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\session.ps1'
    $s -Mode start   -RunDir ..\m4\<name> -Demo <demo> [-Sequence seq.json] [-Exec 'demo_gototick 127309']
                     [-Settings patch.json] [-Width 1600 -Height 900] [-Dll <server.dll>] [-History <.hudhist>]
    $s -Mode steps   -RunDir ..\m4\<name> -Steps moment1.steps     (drive.py; screenshots go to <RunDir>\shots)
    $s -Mode finish  -RunDir ..\m4\<name>                          (close the game, keep logs and CSVs)
    $s -Mode restore -RunDir ..\m4\<name>                          (settings, Steam cfg, Steam, gameinfo check)

  start: backs up the Steam cfg folder and csdm_settings.json (first start only, so a second start to check a saved
  setting keeps the originals), applies -Settings (a JSON object of settings, e.g. {"csdm_overlay_scale": 1.2}),
  starts Steam -silent if needed, hard-links the demo into <RunDir>\demo with -Sequence as its <demo>.dem.json, then
  testbench.ps1 -Csv -KeepRunning, with -History as the history file the launcher would give the plugin. -Sequence
  is a file, not a string: JSON loses its quotes through powershell -File.
  finish: testbench.ps1 -CleanupOnly; csdm.log, the HUD's CSVs and the saved settings go to <RunDir>\run<N>.
  Always end with restore, also after a failed run.
#>
param(
    [Parameter(Mandatory)] [ValidateSet('start', 'steps', 'finish', 'restore')] [string]$Mode,
    [Parameter(Mandatory)] [string]$RunDir,
    [string]$Demo = '',
    [string]$Sequence = '',
    [string]$Exec = '',
    [string]$Settings = '',
    [int]$Width = 1600,
    [int]$Height = 900,
    [string]$Dll = '',
    [string]$History = '',
    [string]$Steps = '',
    [string]$GameRoot = ''
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common.psm1') -Force
$copy = Get-TestCopy $GameRoot
New-Item -ItemType Directory -Force $RunDir | Out-Null
$RunDir = (Resolve-Path $RunDir).Path
$statePath = Join-Path $RunDir 'session.json'
$cfgStore = Join-Path $RunDir 'steamcfg-backup'
$testbench = Join-Path $Repo 'tools\testbench.ps1'
$utf8 = New-Object Text.UTF8Encoding($false)

function Save-State($State) { [IO.File]::WriteAllText($statePath, ($State | ConvertTo-Json), $utf8) }
$state = if (Test-Path $statePath) { Get-Content $statePath -Raw | ConvertFrom-Json } else { $null }

if ($Mode -eq 'start') {
    if (-not $Demo) { throw '-Demo is needed to start' }
    Assert-NoCs2
    # The game would run with nothing to put back.
    if ($state -and -not (Test-SteamCfgBackup $cfgStore)) {
        throw "the session in $RunDir has no Steam cfg backup left: finish it with -Mode restore, then start again"
    }
    if (-not $state) {
        if (-not (Invoke-SteamCfg backup $cfgStore)) { throw 'Steam cfg backup failed' }
        $hadSettings = Test-Path $copy.Settings
        if ($hadSettings) { Copy-Item $copy.Settings (Join-Path $RunDir 'csdm_settings.before.json') }
        $state = [pscustomobject]@{ StartedSteam = $false; HadSettings = $hadSettings; Runs = 0 }
        Save-State $state
    }
    if ($Settings) {
        $patch = Get-Content $Settings -Raw | ConvertFrom-Json
        Set-HudSettings $copy $patch
        "settings: $(($patch.PSObject.Properties | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ', ')"
    }
    if (Start-SteamIfNeeded) { $state.StartedSteam = $true; Save-State $state }

    $actions = if ($Sequence) { [IO.File]::ReadAllText((Resolve-Path $Sequence).Path) } else { '' }
    $linked = New-DemoLink (Resolve-Demo $Demo) (Join-Path $RunDir 'demo') $actions

    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $testbench, '-Demo', $linked, '-GameRoot', $copy.Root,
        '-Csv', '-KeepRunning', '-Width', $Width, '-Height', $Height)
    if ($Exec) { $arguments += @('-Exec', $Exec) }
    $dllPath = Get-PluginDll $Dll
    if ($Dll) { $arguments += @('-Dll', $dllPath) }
    if ($History) { $arguments += @('-HistoryFile', (Resolve-Path $History).Path) }
    "run $($state.Runs + 1) dll $dllPath sha256 $((Get-FileHash $dllPath).Hash)" | Write-Utf8Tee (Join-Path $RunDir 'dll.txt') -Append
    & powershell @arguments
    exit $LASTEXITCODE
}

if (-not $state) { throw "no session in ${RunDir}: run -Mode start first" }

if ($Mode -eq 'steps') {
    if (-not $Steps) { throw '-Steps is needed' }
    $proc = Get-TestCopyProcess $copy | Select-Object -First 1
    if (-not $proc) { throw 'the test copy is not running' }
    New-Item -ItemType Directory -Force (Join-Path $RunDir 'shots') | Out-Null
    $name = [IO.Path]::GetFileNameWithoutExtension($Steps)
    # drive.py prints UTF-8; PowerShell decodes a program's output with the console's encoding.
    $consoleEncoding = [Console]::OutputEncoding
    [Console]::OutputEncoding = $utf8
    try {
        & python -I (Join-Path $PSScriptRoot 'drive.py') $proc.Id (Resolve-Path $Steps).Path (Join-Path $RunDir 'shots') $copy.Log |
            Write-Utf8Tee (Join-Path $RunDir "timeline-$name.txt")
        $driveCode = $LASTEXITCODE
    } finally { [Console]::OutputEncoding = $consoleEncoding }
    exit $driveCode
}

if ($Mode -eq 'finish') {
    $state.Runs = $state.Runs + 1
    Save-State $state
    $keep = New-Item -ItemType Directory -Force (Join-Path $RunDir "run$($state.Runs)")
    try {
        & powershell -NoProfile -ExecutionPolicy Bypass -File $testbench -GameRoot $copy.Root -CleanupOnly
        $cleanCode = $LASTEXITCODE
    } finally {
        try { Stop-Gracefully @(Get-TestCopyProcess $copy) | Out-Null } catch { Write-Host $_ }
        Move-HudLogs $copy -Folder $keep.FullName
        if (Test-Path $copy.Settings) { Copy-Item $copy.Settings (Join-Path $keep.FullName 'csdm_settings.after.json') -Force }
        "kept in $($keep.FullName): $((Get-ChildItem $keep.FullName).Name -join ', ')"
    }
    exit $cleanCode
}

# restore
if (Get-TestCopyProcess $copy) { throw 'the test copy is still running: run -Mode finish first' }
$before = Join-Path $RunDir 'csdm_settings.before.json'
if ($state.HadSettings) {
    Copy-Item $before $copy.Settings -Force
    "settings restored: $((Get-FileHash $copy.Settings).Hash -eq (Get-FileHash $before).Hash)"
} elseif (Test-Path $copy.Settings) {
    Remove-Item $copy.Settings -Confirm:$false
    'settings: removed (there were none before)'
}
# Put back by hand (steamcfg.ps1), the backup is gone.
if (Test-SteamCfgBackup $cfgStore) {
    $restored = Invoke-SteamCfg restore $cfgStore "tools\ingame\session.ps1 -Mode restore -RunDir $RunDir"
} else {
    "Steam cfg: no backup left in $cfgStore, put back already"
    $restored = $true
}
# Once: a retried restore mustn't close a Steam started since.
if ($state.StartedSteam) {
    Stop-Steam
    $state.StartedSteam = $false
    Save-State $state
}
$gameinfoSame = Test-Gameinfo $copy
# Kept while the backup is, so -Mode restore can be run again.
if ($restored) { Remove-Item $statePath -Confirm:$false }
if (-not $restored -or -not $gameinfoSame) { exit 1 }
