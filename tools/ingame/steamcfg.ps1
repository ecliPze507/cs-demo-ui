<#
.SYNOPSIS
  Backs up, restores or checks the Steam account's CS2 cfg folders (userdata\<id>\730\local\cfg), byte for byte.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\steamcfg.ps1 -Mode backup|restore|check [-Store <dir>]

  The test copy writes the account's cs2_machine_convars.vcfg within 30 s of starting, and the main install shares
  it, dev convars included. So: backup before a run, restore after (refused while CS2 runs), check to compare.
  Default store: out\steamcfg-backup in this checkout. Files the game added since the backup are listed, not deleted.
#>
param(
    [Parameter(Mandatory)] [ValidateSet('backup', 'restore', 'check')] [string]$Mode,
    [string]$Store = ''
)

$ErrorActionPreference = 'Stop'
if (-not $Store) { $Store = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'out\steamcfg-backup' }
New-Item -ItemType Directory -Force $Store | Out-Null
$Store = (Resolve-Path $Store).Path
$steam = (Get-ItemProperty 'HKCU:\Software\Valve\Steam').SteamPath
$dirs = @(Get-ChildItem (Join-Path $steam 'userdata\*\730\local\cfg') -Directory)
if (-not $dirs) { throw "no CS2 cfg folder under $steam\userdata" }

function Hashes([string]$Dir, [string]$Only = '') {
    Get-ChildItem $Dir -Recurse -File |
        Where-Object { -not $Only -or (Test-Path (Join-Path $Only $_.FullName.Substring($Dir.Length))) } |
        ForEach-Object { "$($_.FullName.Substring($Dir.Length)) $((Get-FileHash $_.FullName).Hash)" }
}

$same = $true
foreach ($d in $dirs) {
    $id = $d.FullName.Split('\')[-4]
    $dst = Join-Path $Store $id
    if ($Mode -eq 'backup') {
        New-Item -ItemType Directory -Force $dst | Out-Null
        Copy-Item "$($d.FullName)\*" $dst -Recurse -Force
    }
    if ($Mode -ne 'backup' -and -not (Test-Path $dst)) { throw "no backup for account $id in $Store" }
    if ($Mode -eq 'restore') {
        if (Get-Process cs2 -ErrorAction SilentlyContinue) { throw 'CS2 is running: close it before restoring' }
        Get-ChildItem $d.FullName -Recurse -File |
            Where-Object { -not (Test-Path (Join-Path $dst $_.FullName.Substring($d.FullName.Length))) } |
            ForEach-Object { "added since the backup (left in place): $($_.FullName)" }
        Copy-Item "$dst\*" $d.FullName -Recurse -Force
    }
    $diff = Compare-Object @(Hashes $dst) @(Hashes $d.FullName $dst)
    if ($diff) { $same = $false }
    "$Mode $id : $(@(Get-ChildItem $dst -Recurse -File).Count) files, identical=$(-not $diff)"
    if ($diff) { $diff | Format-Table -AutoSize | Out-String }
}
if ($Mode -ne 'backup' -and -not $same) { exit 1 }
