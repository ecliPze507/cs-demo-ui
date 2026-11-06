# Shared by run.ps1 and session.ps1 (dot-sourced). Paths: this checkout, its parent folder (the workspace with
# cs2-test, demos, baseline), and the test copy of CS2.
$IngameDir = $PSScriptRoot
$Repo = Split-Path -Parent (Split-Path -Parent $IngameDir)
$Workspace = Split-Path -Parent $Repo

function Resolve-GameRoot([string]$GameRoot) {
    if (-not $GameRoot) { $GameRoot = Join-Path $Workspace 'cs2-test' }
    $GameRoot = (Resolve-Path $GameRoot).Path
    if ($GameRoot -match '\\steamapps\\common\\') { throw "Refusing to touch Steam's own install: $GameRoot" }
    $GameRoot
}

# A demo path as given, or relative to the workspace's demos folder.
function Resolve-Demo([string]$Demo) {
    if (Test-Path $Demo) { return (Resolve-Path $Demo).Path }
    $inDemos = Join-Path (Join-Path $Workspace 'demos') $Demo
    if (Test-Path $inDemos) { return (Resolve-Path $inDemos).Path }
    throw "demo not found: $Demo"
}

function Get-TestCopyProcess([string]$GameRoot) {
    Get-CimInstance Win32_Process -Filter "Name='cs2.exe'" | Where-Object { $_.ExecutablePath -like "$GameRoot\*" }
}

function Assert-NoCs2 {
    if (Get-Process cs2 -ErrorAction SilentlyContinue) { throw 'CS2 is already running (main install or test copy)' }
}

# testbench.ps1 needs Steam. Returns $true when this call started it, so the caller can shut it down again.
function Start-SteamIfNeeded {
    if (Get-Process steam -ErrorAction SilentlyContinue) { return $false }
    $steamExe = Join-Path (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath 'steam.exe'
    Start-Process -FilePath $steamExe -ArgumentList '-silent'
    for ($i = 0; $i -lt 90 -and -not (Get-Process steamwebhelper -ErrorAction SilentlyContinue); $i++) { Start-Sleep 1 }
    Start-Sleep 20
    Write-Host 'started Steam -silent'
    $true
}

function Stop-Steam {
    $steamExe = Join-Path (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath 'steam.exe'
    Start-Process -FilePath $steamExe -ArgumentList '-shutdown'
    'Steam shutdown requested'
}

# Closes the test copy's window, then kills what's left after 15 s. Never touches the main install's CS2.
function Stop-TestCopy([string]$GameRoot) {
    foreach ($p in @(Get-TestCopyProcess $GameRoot)) {
        $proc = Get-Process -Id $p.ProcessId -ErrorAction SilentlyContinue
        if ($proc) { $proc.CloseMainWindow() | Out-Null }
    }
    for ($i = 0; $i -lt 15 -and (Get-TestCopyProcess $GameRoot); $i++) { Start-Sleep 1 }
    foreach ($p in @(Get-TestCopyProcess $GameRoot)) { Stop-Process -Id $p.ProcessId -Force -Confirm:$false }
    Start-Sleep 3
}

# Prints steamcfg.ps1's lines, returns only its exit code (0 = done and identical).
function Invoke-SteamCfg([string]$Mode, [string]$Store) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $IngameDir 'steamcfg.ps1') -Mode $Mode -Store $Store |
        Out-Host
    $LASTEXITCODE
}

# The test copy's gameinfo.gi against the hash in <workspace>\baseline (testbench.ps1 also checks it per run).
function Test-Gameinfo([string]$GameRoot) {
    $hash = (Get-FileHash (Join-Path $GameRoot 'game\csgo\gameinfo.gi')).Hash
    $baseline = Join-Path $Workspace 'baseline\main-gameinfo.sha256.txt'
    if (-not (Test-Path $baseline)) { return "gameinfo.gi $($hash.Substring(0, 8)) (no baseline file)" }
    $expected = (Select-String -Path $baseline -Pattern 'Hash\s*:\s*([0-9A-F]{64})').Matches[0].Groups[1].Value
    "gameinfo.gi same as baseline: $($hash -eq $expected)"
}
