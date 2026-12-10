<#
.SYNOPSIS
  Spike only, never run so far: written on Linux from tools\testbench.ps1. Read it before the first run.

  Plays a demo in the CS2 test copy (never Steam's own install) with the Panorama panel mounted, leaves the game
  running, and cleans up with -Cleanup. Launches the game: each run needs the user's OK.

  -Mount vpk    game\csgo\cs_demo_ui_pano.vpk and the line "Game csgo/cs_demo_ui_pano.vpk" (as the other projects)
  -Mount loose  the compiled script as a plain file under game\csgo\cs_demo_ui_pano\ and "Game csgo/cs_demo_ui_pano"
  -TrueView     adds +cl_demo_predict 2
  -PluginDll    also installs the native plugin as the test bench does, for both panels side by side (-Csv: its logs)
  -NoInsecure   starts CS2 without -insecure. Only with -ThrowawayAccount: a Steam account you can lose, offline,
                no server joined. Never with -PluginDll.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File spikes\panorama\ingame.ps1 -Demo C:\demos\m.dem -History m.hudhist
  powershell -NoProfile -ExecutionPolicy Bypass -File spikes\panorama\ingame.ps1 -Cleanup
#>
param(
    [string]$Demo = '',
    [string]$History = '',
    [ValidateSet('vpk', 'loose')] [string]$Mount = 'vpk',
    [string]$PluginDll = '',
    [switch]$Csv,
    # TrueView on, as the launcher starts CS2 with a history file.
    [switch]$TrueView,
    [switch]$NoInsecure,
    [switch]$ThrowawayAccount,
    [string]$Players = '',
    [int]$TickOffset = 0,
    [string]$GameRoot = '',
    [int]$Width = 1600,
    [int]$Height = 900,
    [string[]]$GameArgs = @(),
    [switch]$Cleanup
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
Import-Module (Join-Path $here '..\..\tools\common.psm1') -Force
$copy = Get-TestCopy $GameRoot
$name = 'cs_demo_ui_pano'
$panoFolder = Join-Path $copy.Csgo $name
$panoVpk = Join-Path $copy.Csgo "$name.vpk"
$pluginFolder = Join-Path $copy.Csgo $SessionFolder
$stateFile = Join-Path $copy.Root 'pano-state.txt'
$cfgStore = Join-Path $copy.Root 'pano-steamcfg'
$consoleLog = Join-Path $copy.Csgo 'console.log'
$bytesText = [Text.Encoding]::GetEncoding(28591)
$installed = @($panoFolder, $panoVpk, $pluginFolder)

function Add-GameLine([string]$line) {
    # Above "Game csgo": CS2 searches the paths in order.
    $raw = [IO.File]::ReadAllText($copy.Gameinfo, $bytesText)
    $m = [regex]::Match($raw, '(?m)^([ \t]*)Game\tcsgo(\r?)$')
    if (-not $m.Success) { throw 'Game csgo line not found in gameinfo.gi' }
    $raw = $raw.Insert($m.Index, "$($m.Groups[1].Value)$line`t$SessionMarker pano$($m.Groups[2].Value)`n")
    [IO.File]::WriteAllText($copy.Gameinfo, $raw, $bytesText)
}

function Remove-Install([string]$expectedHash) {
    if (Stop-Gracefully @(Get-TestCopyProcess $copy) 30) { Write-Host 'CS2 did not close in 30 s: killed' }
    $null = Wait-Until -Seconds 30 -PollMilliseconds 500 {
        foreach ($path in $installed) {
            if (Test-Path $path) { try { Remove-Item $path -Recurse -Force -Confirm:$false } catch {} }
        }
        -not ($installed | Where-Object { Test-Path $_ })
    }
    $raw = [IO.File]::ReadAllText($copy.Gameinfo, $bytesText)
    $kept = [regex]::Replace($raw, "(?m)^[^\r\n]*$([regex]::Escape($SessionMarker))[^\r\n]*(\r?\n|$)", '')
    if ($kept -ne $raw) { [IO.File]::WriteAllText($copy.Gameinfo, $kept, $bytesText) }
    $clean = -not ($installed | Where-Object { Test-Path $_ })
    if ($expectedHash) { $clean = $clean -and ((Get-FileHash $copy.Gameinfo).Hash -eq $expectedHash) }
    if (Test-Path $cfgStore) {
        $restored = -not (Sync-SteamCfg restore $cfgStore | Where-Object { -not $_.Identical })
        if ($restored) { Remove-Item $cfgStore -Recurse -Force -Confirm:$false }
        $clean = $clean -and $restored
    }
    $clean
}

if ($Cleanup) {
    $expected = if (Test-Path $stateFile) { Get-Content $stateFile } else { $null }
    $ok = Remove-Install $expected
    if (Test-Path $stateFile) { Remove-Item $stateFile -Confirm:$false }
    if (Test-Path $consoleLog) { Copy-Item $consoleLog (Join-Path $copy.Root 'pano-console.log') -Force }
    Move-HudLogs $copy -Prefix (Join-Path $copy.Root 'pano')
    "clean: $ok; console log: $(Join-Path $copy.Root 'pano-console.log')"
    exit ([int](-not $ok))
}

if (-not $Demo) { throw '-Demo is needed, except with -Cleanup' }
if ($NoInsecure -and -not $ThrowawayAccount) { throw '-NoInsecure only with -ThrowawayAccount: see the header' }
if ($NoInsecure -and $PluginDll) { throw 'Never the plugin DLL without -insecure' }
if (-not (Test-Path $copy.Exe)) { throw "cs2.exe not found under $($copy.Root)" }
Assert-NoCs2
if (Get-Process faceitservice, faceit -ErrorAction SilentlyContinue) { throw 'FACEIT AC is running' }
if (-not (Get-Process steam -ErrorAction SilentlyContinue)) { throw 'Steam must be running' }
if (($installed | Where-Object { Test-Path $_ }) -or (Test-Path $cfgStore) -or
    (Select-String -Path $copy.Gameinfo -SimpleMatch $SessionMarker -Quiet)) {
    throw 'Leftovers from a previous run; use -Cleanup'
}
$Demo = (Resolve-Path $Demo).Path

# Built before anything is installed, from the test copy's own script.
$staged = Join-Path $copy.Root "pano-staged-$Mount"
if (Test-Path $staged) { Remove-Item $staged -Recurse -Force -Confirm:$false }
$build = @('-I', (Join-Path $here 'build.py'), '--game', $copy.Csgo, '--out', $staged, '--tick-offset', "$TickOffset")
if ($History) { $build += @('--history', (Resolve-Path $History).Path) } else { $build += '--synthetic' }
if ($Players) { $build += @('--players', $Players) }
if ($Mount -eq 'loose') { $build += '--loose' }
& python @build
if ($LASTEXITCODE -ne 0) { throw 'build.py failed' }

$originalHash = (Get-FileHash $copy.Gameinfo).Hash
Set-Content -Path $stateFile -Value $originalHash
$null = Sync-SteamCfg backup $cfgStore
if ($Mount -eq 'vpk') {
    Move-Item $staged $panoVpk
    Add-GameLine "Game`tcsgo/$name.vpk"
} else {
    Move-Item $staged $panoFolder
    Add-GameLine "Game`tcsgo/$name"
}
if ($PluginDll) {
    New-Item -ItemType Directory -Force (Join-Path $pluginFolder 'bin') | Out-Null
    Copy-Item (Resolve-Path $PluginDll).Path (Join-Path $pluginFolder 'bin\server.dll')
    Add-GameLine "Game`tcsgo/$SessionFolder"
    Remove-HudLogs $copy
    [Environment]::SetEnvironmentVariable('HUD_CSV', $(if ($Csv) { '1' } else { '' }))
    [Environment]::SetEnvironmentVariable('HUD_HISTORY_FILE', $(if ($History) { (Resolve-Path $History).Path } else { '' }))
}
if (Test-Path $consoleLog) { Remove-Item $consoleLog -Force -Confirm:$false }

$options = @('-novid', '-sw', '-width', "$Width", '-height', "$Height", '-condebug', '-consolelog',
    '+engine_no_focus_sleep', '0') + $GameArgs + $(if ($TrueView) { @('+cl_demo_predict', '2') } else { @() }) + @('+playdemo', "`"$Demo`"")
if (-not $NoInsecure) { $options = @('-insecure') + $options }
Start-Process -FilePath $copy.Exe -WorkingDirectory $copy.Bin -ArgumentList $options
$proc = Wait-Until -Seconds 30 { Get-TestCopyProcess $copy | Select-Object -First 1 }
[Environment]::SetEnvironmentVariable('HUD_CSV', $null)
[Environment]::SetEnvironmentVariable('HUD_HISTORY_FILE', $null)
$commandLine = if ($proc) { (Get-CimInstance Win32_Process -Filter "ProcessId=$($proc.Id)").CommandLine } else { '' }
if (-not $NoInsecure -and $commandLine -notmatch '(^|\s)-insecure(\s|$)') {
    Remove-Install $originalHash | Out-Null
    throw 'CS2 did not start from the copy with -insecure'
}
"started: mount=$Mount insecure=$(-not $NoInsecure) plugin=$([bool]$PluginDll). Left running; clean up with -Cleanup"
