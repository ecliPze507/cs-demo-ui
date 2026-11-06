<#
.SYNOPSIS
  Test T8: does OBS Game Capture show the HUD panel? Plays a demo on the SEPARATE copy of CS2 (via testbench.ps1),
  starts OBS with its own test profile and scene collection, and drives it over obs-websocket: runs a stretch with no
  capture, adds a Game Capture of the CS2 window, records, and saves screenshots of the capture once a second.
  Afterwards it closes OBS, cleans up the game copy and restores OBS's whole config folder from a backup, so the
  person's own profiles, scenes and websocket setting are left as they were. Exits 1 when either cleanup fails.

  Outputs in -OutDir: the recording, source-NN.png (the capture) and program-NN.png (what OBS records), events.csv
  (wall time and demo tick at each step, for frame-rate windows), csdm.log and the HUD's CSVs, obs.log,
  obs-stats.json. Frame rate = hud-ticks.csv rows per 64 ticks, at 1x.

  OBS must be installed and closed; Steam must be running. NVENC needs a newer NVIDIA driver than 560.94 in OBS 33,
  so the default encoder is x264.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File tools\obs_capture.ps1 -Demo ..\demos\shadow_1\MM_1.dem
#>
param(
    [Parameter(Mandatory)] [string]$Demo,
    # Round start and player to watch.
    [int]$Tick = 65487,
    [int]$Player = 7,
    [int]$BaselineSeconds = 20,
    [int]$RecordSeconds = 20,
    [ValidateSet('x264', 'nvenc')] [string]$Encoder = 'x264',
    [string]$OutDir = '',
    [string]$GameRoot = ''
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
if (-not $OutDir) { $OutDir = Join-Path $Workspace 'm4\obs' }
$copy = Get-TestCopy $GameRoot
$Demo = (Resolve-Path $Demo).Path
$testbench = Join-Path $PSScriptRoot 'testbench.ps1'
# OBS's installer names its folder in the registry.
$obsDir = Join-Path (Get-ItemProperty 'HKLM:\SOFTWARE\OBS Studio').'(default)' 'bin\64bit'
$cfg = Join-Path $env:APPDATA 'obs-studio'
$backup = Join-Path $env:TEMP 'cs-demo-ui-obs-config-backup'
# The copy is made here and renamed to $backup when whole, so a copy cut short is never taken for a backup.
$partial = "$backup.partial"
$profileName = 'cs-demo-ui-T8'
New-Item -ItemType Directory -Force $OutDir | Out-Null
# OBS resolves relative paths against its own folder.
$OutDir = (Resolve-Path $OutDir).Path
$events = New-Object System.Collections.ArrayList
function Mark($what) { $t = Get-CsvTick; $e = [pscustomobject]@{ time = (Get-Date).ToString('HH:mm:ss.fff'); tick = $t; what = $what }; [void]$events.Add($e); "$($e.time) tick=$t $what" }

# The HUD's per-tick log: the one a run's set of logs names <name>.csv (common.psm1).
$ticksLog = Join-Path $copy.Bin @($HudLogs.Keys | Where-Object { $HudLogs[$_] -eq '.csv' })[0]

function Get-CsvTick {
    if (-not (Test-Path $ticksLog)) { return $null }
    $fs = [IO.File]::Open($ticksLog, 'Open', 'Read', 'ReadWrite')
    try {
        $n = [Math]::Min(8192, $fs.Length); $fs.Seek(-$n, 'End') | Out-Null
        $buf = New-Object byte[] $n; [void]$fs.Read($buf, 0, $n)
        $lines = [Text.Encoding]::ASCII.GetString($buf) -split "`n" | Where-Object { $_ -match '^\d+,' }
        if ($lines) { return [int](($lines[-1] -split ',')[0]) } else { return $null }
    } finally { $fs.Close() }
}

# obs-websocket v5 client (PowerShell 5.1, no extra modules).
$script:ws = $null; $script:reqId = 0; $ct = [Threading.CancellationToken]::None
function Ws-Recv {
    $buf = New-Object byte[] 65536; $ms = New-Object IO.MemoryStream
    do { $r = $script:ws.ReceiveAsync((New-Object 'ArraySegment[byte]' -ArgumentList (, $buf)), $ct).Result; $ms.Write($buf, 0, $r.Count) } until ($r.EndOfMessage)
    [Text.Encoding]::UTF8.GetString($ms.ToArray()) | ConvertFrom-Json
}
function Ws-Send($obj) {
    $b = [Text.Encoding]::UTF8.GetBytes(($obj | ConvertTo-Json -Depth 10 -Compress))
    $script:ws.SendAsync((New-Object 'ArraySegment[byte]' -ArgumentList (, $b)), 'Text', $true, $ct).Wait()
}
function B64Sha([string]$s) { [Convert]::ToBase64String([Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($s))) }
function Obs-Connect([string]$password) {
    $deadline = (Get-Date).AddSeconds(60)
    while ($true) {
        try {
            $script:ws = New-Object System.Net.WebSockets.ClientWebSocket
            $script:ws.Options.AddSubProtocol('obswebsocket.json')
            $script:ws.ConnectAsync([Uri]'ws://127.0.0.1:4455', $ct).Wait(); break
        } catch { if ((Get-Date) -gt $deadline) { throw 'obs-websocket did not come up' }; Start-Sleep 1 }
    }
    $hello = Ws-Recv
    $identify = @{ rpcVersion = 1; eventSubscriptions = 0 }
    if ($hello.d.authentication) { $identify.authentication = B64Sha ((B64Sha ($password + $hello.d.authentication.salt)) + $hello.d.authentication.challenge) }
    Ws-Send @{ op = 1; d = $identify }
    $id = Ws-Recv; if ($id.op -ne 2) { throw "identify failed: $($id | ConvertTo-Json -Compress)" }
}
Add-Type -Namespace T8 -Name W -MemberDefinition @'
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, System.Text.StringBuilder s, int n);
[DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, System.Text.StringBuilder s, int n);
[DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
public delegate bool EnumProc(IntPtr h, IntPtr l);
[DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
public static System.Collections.Generic.List<string> Windows(uint pid) {
  var list = new System.Collections.Generic.List<string>();
  EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) {
    var t = new System.Text.StringBuilder(256); var c = new System.Text.StringBuilder(256); GetWindowText(h, t, 256); GetClassName(h, c, 256);
    list.Add(t + " [" + c + "]"); } return true; }, IntPtr.Zero);
  return list; }
'@
function Obs([string]$type, $data = $null, [switch]$NoThrow) {
    $script:reqId++
    $d = @{ requestType = $type; requestId = "$script:reqId" }; if ($data) { $d.requestData = $data }
    Ws-Send @{ op = 6; d = $d }
    do { $m = Ws-Recv } until ($m.op -eq 7 -and $m.d.requestId -eq "$script:reqId")
    if (-not $m.d.requestStatus.result -and -not $NoThrow) { throw "$type failed: $($m.d.requestStatus.code) $($m.d.requestStatus.comment)" }
    $m.d.responseData
}

if (Get-Process obs64 -ErrorAction SilentlyContinue) { throw 'OBS is already running; close it first' }
# A restore that worked deletes the backup.
if (Test-Path $backup) {
    $made = (Get-Item $backup).LastWriteTime.ToString('d MMM yyyy HH:mm')
    throw "$backup holds an OBS config backup from $made. If the run that made it didn't finish or said obs config " +
        "restored: False, put it back: robocopy `"$backup`" `"$cfg`" /MIR. If that run restored it, delete it (the tools " +
        "before the refactor branch kept every backup)."
}
# Cut short, the run changed nothing yet.
if (Test-Path $partial) { Remove-Item $partial -Recurse -Force -Confirm:$false }
robocopy $cfg $partial /MIR /R:2 /W:1 /NFL /NDL /NJH /NJS | Out-Null
# The restore mirrors the backup over the config, so it must be whole: robocopy under 8 and every file the same (a
# robocopy killed from outside exits 1).
$code = $LASTEXITCODE
if ($code -lt 0 -or $code -ge 8 -or (Compare-Object @(Get-FolderHashes $cfg) @(Get-FolderHashes $partial))) {
    Remove-Quietly $partial
    throw "backing up the OBS config failed: robocopy exited with $code, or the copy differs"
}
Rename-Item $partial (Split-Path $backup -Leaf)
try {
    $wsCfgPath = Join-Path $cfg 'plugin_config\obs-websocket\config.json'
    $wsCfg = Get-Content $wsCfgPath -Raw | ConvertFrom-Json
    $password = $wsCfg.server_password
    $wsCfg.server_enabled = $true
    [IO.File]::WriteAllText($wsCfgPath, ($wsCfg | ConvertTo-Json), (New-Object Text.UTF8Encoding($false)))
    $profDir = Join-Path $cfg "basic\profiles\$profileName"
    New-Item -ItemType Directory -Force $profDir | Out-Null
    @"
[General]
Name=$profileName

[Output]
Mode=Simple

[SimpleOutput]
FilePath=$($OutDir -replace '\\', '\\')
RecFormat2=hybrid_mp4
RecQuality=Small
RecEncoder=$Encoder
StreamEncoder=$Encoder
Preset=veryfast
VBitrate=6000
FilenameFormatting=T8 %CCYY-%MM-%DD %hh-%mm-%ss

[Video]
BaseCX=1280
BaseCY=720
OutputCX=1280
OutputCY=720
FPSType=0
FPSCommon=60
"@ | Set-Content -Path (Join-Path $profDir 'basic.ini') -Encoding UTF8

    # The game at the round start, 1x, the HUD's CSVs on (one row per frame).
    & powershell -NoProfile -ExecutionPolicy Bypass -File $testbench -Flavour hud -Demo $Demo -GameRoot $copy.Root -Csv -KeepRunning -Exec "demo_gototick $Tick;spec_player $Player"
    if ($LASTEXITCODE -ne 0) { throw 'testbench failed' }
    Mark 'playback started'

    $cs2 = Get-TestCopyProcess $copy | Select-Object -First 1
    $sb = New-Object Text.StringBuilder 256; [void][T8.W]::GetClassName($cs2.MainWindowHandle, $sb, 256)
    $window = "$($cs2.MainWindowTitle -replace ':', '#3A'):$($sb.ToString() -replace ':', '#3A'):cs2.exe"
    "cs2 window: $window"

    Start-Process -FilePath (Join-Path $obsDir 'obs64.exe') -WorkingDirectory $obsDir -ArgumentList '--profile', "`"$profileName`"", '--disable-updater', '--disable-shutdown-check'
    Obs-Connect $password
    $deadline = (Get-Date).AddSeconds(60)
    while (-not ($v = Obs 'GetVersion' -NoThrow) -and (Get-Date) -lt $deadline) { Start-Sleep 1 }
    "OBS $($v.obsVersion), websocket $($v.obsWebSocketVersion)"
    # Returns once OBS has switched to the new collection (obs-websocket's protocol docs).
    Obs 'CreateSceneCollection' @{ sceneCollectionName = $profileName } -NoThrow | Out-Null
    $scene = (Obs 'GetCurrentProgramScene').currentProgramSceneName
    $vs = Obs 'GetVideoSettings'; "canvas $($vs.baseWidth)x$($vs.baseHeight) -> $($vs.outputWidth)x$($vs.outputHeight) @ $($vs.fpsNumerator)/$($vs.fpsDenominator)"
    Mark 'OBS up, no capture'

    Start-Sleep $BaselineSeconds
    Mark 'baseline end'

    $item = Obs 'CreateInput' @{ sceneName = $scene; inputName = 'CS2'; inputKind = 'game_capture'; sceneItemEnabled = $true
        inputSettings = @{ capture_mode = 'window'; window = $window; priority = 2; capture_cursor = $false } }
    Mark 'game capture created'
    # A game capture has no size until it has hooked the game and received a frame.
    $hooked = Wait-Until -Seconds 30 -PollMilliseconds 200 {
        (Obs 'GetSceneItemTransform' @{ sceneName = $scene; sceneItemId = $item.sceneItemId }).sceneItemTransform.sourceWidth -gt 0
    }
    if (-not $hooked) { 'the game capture has no picture after 30 s; recording anyway' }
    Obs 'StartRecord' | Out-Null
    Mark 'record start'
    $stats = @()
    for ($i = 1; $i -le $RecordSeconds; $i++) {
        Start-Sleep 1
        Obs 'SaveSourceScreenshot' @{ sourceName = 'CS2'; imageFormat = 'png'; imageFilePath = (Join-Path $OutDir ('source-{0:d2}.png' -f $i)) } | Out-Null
        if ($i % 5 -eq 0) { Obs 'SaveSourceScreenshot' @{ sourceName = $scene; imageFormat = 'png'; imageFilePath = (Join-Path $OutDir ('program-{0:d2}.png' -f $i)) } | Out-Null }
        $s = Obs 'GetStats'; $s | Add-Member time (Get-Date).ToString('HH:mm:ss.fff'); $stats += $s
    }
    $stop = Obs 'StopRecord'
    Mark 'record stop'
    "recording: $($stop.outputPath)"
    $stats | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $OutDir 'obs-stats.json')
    $script:ws.Dispose()
} finally {
    # Printed to the host: on Ctrl+C, output or an error stops a finally where it stands. OBS's config, then the
    # game's, before anything that can throw. OBS's new log first: the restore mirrors it away.
    $configRestored = $false
    try {
        $obs = @(Get-Process obs64 -ErrorAction SilentlyContinue)
        foreach ($p in $obs) { Write-Host "OBS windows: $([T8.W]::Windows([uint32]$p.Id) -join ' | ')" }
        if (Stop-Gracefully $obs 30) { Write-Host 'OBS killed after 30 s' }
        $newLog = Get-ChildItem (Join-Path $cfg 'logs') -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1
        if ($newLog -and -not (Test-Path (Join-Path $backup "logs\$($newLog.Name)"))) {
            try { Copy-Item $newLog.FullName (Join-Path $OutDir 'obs.log') } catch { Write-Host "obs.log not kept: $_" }
        }
        robocopy $backup $cfg /MIR /R:2 /W:1 /NFL /NDL /NJH /NJS | Out-Null
        $configRestored = $LASTEXITCODE -lt 8 -and -not (Compare-Object @(Get-FolderHashes $backup) @(Get-FolderHashes $cfg))
    } catch { Write-Host "putting back the OBS config failed: $_" }
    Write-Host "obs config restored: $configRestored"
    & powershell -NoProfile -ExecutionPolicy Bypass -File $testbench -GameRoot $copy.Root -CleanupOnly
    $gameCleaned = $LASTEXITCODE -eq 0
    if ($configRestored) { Remove-Quietly $backup } else { Write-Host "OBS config backup kept: $backup" }
    # The logs before the events: the next run's testbench deletes logs left in the game folder.
    Move-HudLogs $copy -Folder $OutDir
    $events | Export-Csv (Join-Path $OutDir 'events.csv') -NoTypeInformation
}
if (-not ($gameCleaned -and $configRestored)) { exit 1 }
