<#
.SYNOPSIS
  A CS2 TEST COPY session driven by scripted input (drive.py) for screenshots and UX checks, with the Steam cfg folder
  and the copy's csdm_settings.json put back afterwards. Replaces the one-off keys/guide/ux run scripts.
  Only with the user's OK in chat for this run: it launches CS2 and, with -Mode steps, moves the mouse in its window.

    $s = 'powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\session.ps1'
    $s -Mode start   -RunDir ..\m4\<name> -Demo <demo> [-Sequence seq.json] [-Exec 'demo_gototick 127309']
                     [-Settings patch.json] [-Width 1600 -Height 900] [-Dll <server.dll>]
    $s -Mode steps   -RunDir ..\m4\<name> -Steps moment1.steps     (drive.py; screenshots go to <RunDir>\shots)
    $s -Mode finish  -RunDir ..\m4\<name>                          (close the game, keep logs and CSVs)
    $s -Mode restore -RunDir ..\m4\<name>                          (settings, Steam cfg, Steam, gameinfo check)

  start: backs up the Steam cfg folder and csdm_settings.json (first start only, so a second start to check a saved
  setting keeps the originals), applies -Settings (a JSON object of settings, e.g. {"csdm_overlay_scale": 1.2}),
  starts Steam -silent if needed, hard-links the demo into <RunDir>\demo with -Sequence as its <demo>.dem.json, then
  testbench.ps1 -Csv -KeepRunning. -Sequence is a file, not a string: JSON loses its quotes through powershell -File.
  finish: testbench.ps1 -CleanupOnly; csdm.log, hud-*.csv and the saved settings go to <RunDir>\run<N>.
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
    [string]$Steps = '',
    [string]$GameRoot = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$GameRoot = Resolve-GameRoot $GameRoot
New-Item -ItemType Directory -Force $RunDir | Out-Null
$RunDir = (Resolve-Path $RunDir).Path
$bin = Join-Path $GameRoot 'game\bin\win64'
$settingsPath = Join-Path $GameRoot 'game\csgo\cfg\csdm_settings.json'
$statePath = Join-Path $RunDir 'session.json'
$testbench = Join-Path $Repo 'tools\testbench.ps1'
$utf8 = New-Object Text.UTF8Encoding($false)

function Save-State($State) { [IO.File]::WriteAllText($statePath, ($State | ConvertTo-Json), $utf8) }
$state = if (Test-Path $statePath) { Get-Content $statePath -Raw | ConvertFrom-Json } else { $null }

if ($Mode -eq 'start') {
    if (-not $Demo) { throw '-Demo is needed to start' }
    Assert-NoCs2
    if (-not $state) {
        if (Invoke-SteamCfg backup (Join-Path $RunDir 'steamcfg-backup')) { throw 'Steam cfg backup failed' }
        $hadSettings = Test-Path $settingsPath
        if ($hadSettings) { Copy-Item $settingsPath (Join-Path $RunDir 'csdm_settings.before.json') }
        $state = [pscustomobject]@{ StartedSteam = $false; HadSettings = $hadSettings; Runs = 0 }
        Save-State $state
    }
    if ($Settings) {
        $json = if (Test-Path $settingsPath) { Get-Content $settingsPath -Raw | ConvertFrom-Json } else { [pscustomobject]@{} }
        $patch = Get-Content $Settings -Raw | ConvertFrom-Json
        foreach ($p in $patch.PSObject.Properties) { $json | Add-Member -NotePropertyName $p.Name -NotePropertyValue $p.Value -Force }
        [IO.File]::WriteAllText($settingsPath, ($json | ConvertTo-Json -Depth 5), $utf8)
        "settings: $(($patch.PSObject.Properties | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ', ')"
    }
    if (Start-SteamIfNeeded) { $state.StartedSteam = $true; Save-State $state }

    # The actions file sits next to the demo, so play a hard link of it from the run folder.
    $source = Resolve-Demo $Demo
    $demoDir = New-Item -ItemType Directory -Force (Join-Path $RunDir 'demo')
    $linked = Join-Path $demoDir.FullName (Split-Path -Leaf $source)
    if (-not (Test-Path $linked)) {
        try { New-Item -ItemType HardLink -Path $linked -Target $source | Out-Null } catch { Copy-Item $source $linked }
    }
    if ($Sequence) { Copy-Item $Sequence "$linked.json" -Force }
    elseif (Test-Path "$linked.json") { Remove-Item "$linked.json" -Confirm:$false }

    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $testbench, '-Demo', $linked, '-GameRoot', $GameRoot,
        '-Csv', '-KeepRunning', '-Width', $Width, '-Height', $Height)
    if ($Exec) { $arguments += @('-Exec', $Exec) }
    if ($Dll) { $arguments += @('-Dll', (Resolve-Path $Dll).Path) }
    $dllPath = if ($Dll) { (Resolve-Path $Dll).Path } else { Join-Path $Repo 'out\plugin-hud-Release\server.dll' }
    "run $($state.Runs + 1) dll $dllPath sha256 $((Get-FileHash $dllPath).Hash)" | Tee-Object -Append (Join-Path $RunDir 'dll.txt')
    & powershell @arguments
    exit $LASTEXITCODE
}

if (-not $state) { throw "no session in ${RunDir}: run -Mode start first" }

if ($Mode -eq 'steps') {
    if (-not $Steps) { throw '-Steps is needed' }
    $proc = Get-TestCopyProcess $GameRoot | Select-Object -First 1
    if (-not $proc) { throw 'the test copy is not running' }
    New-Item -ItemType Directory -Force (Join-Path $RunDir 'shots') | Out-Null
    $name = [IO.Path]::GetFileNameWithoutExtension($Steps)
    $timeline = Join-Path $RunDir "timeline-$name.txt"
    & python -I (Join-Path $IngameDir 'drive.py') $proc.ProcessId (Resolve-Path $Steps).Path (Join-Path $RunDir 'shots') `
        (Join-Path $bin 'csdm.log') | Tee-Object $timeline
    exit $LASTEXITCODE
}

if ($Mode -eq 'finish') {
    $state.Runs = $state.Runs + 1
    Save-State $state
    $keep = New-Item -ItemType Directory -Force (Join-Path $RunDir "run$($state.Runs)")
    try {
        $demoFile = Get-ChildItem (Join-Path $RunDir 'demo') -Filter '*.dem' | Select-Object -First 1
        & powershell -NoProfile -ExecutionPolicy Bypass -File $testbench -Demo $demoFile.FullName -GameRoot $GameRoot -CleanupOnly
    } finally {
        Stop-TestCopy $GameRoot
        if (Test-Path (Join-Path $bin 'csdm.log')) { Copy-Item (Join-Path $bin 'csdm.log') $keep.FullName -Force }
        Get-ChildItem $bin -Filter 'hud-*.csv' | Move-Item -Destination $keep.FullName -Force
        if (Test-Path $settingsPath) { Copy-Item $settingsPath (Join-Path $keep.FullName 'csdm_settings.after.json') -Force }
        "kept in $($keep.FullName): $((Get-ChildItem $keep.FullName).Name -join ', ')"
    }
    exit 0
}

# restore
if (Get-TestCopyProcess $GameRoot) { throw 'the test copy is still running: run -Mode finish first' }
$before = Join-Path $RunDir 'csdm_settings.before.json'
if ($state.HadSettings) {
    Copy-Item $before $settingsPath -Force
    "settings restored: $((Get-FileHash $settingsPath).Hash -eq (Get-FileHash $before).Hash)"
} elseif (Test-Path $settingsPath) {
    Remove-Item $settingsPath -Confirm:$false
    'settings: removed (there were none before)'
}
$restore = Invoke-SteamCfg restore (Join-Path $RunDir 'steamcfg-backup')
if ($restore) { "STEAM CFG NOT RESTORED: run tools\ingame\steamcfg.ps1 -Mode restore -Store $RunDir\steamcfg-backup" }
if ($state.StartedSteam) { Stop-Steam }
Test-Gameinfo $GameRoot
Remove-Item $statePath -Confirm:$false
if ($restore) { exit 1 }
