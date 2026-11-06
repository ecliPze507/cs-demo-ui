<#
.SYNOPSIS
  Backs up, restores or checks the Steam account's CS2 cfg folders (userdata\<id>\730\local\cfg), byte for byte.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\steamcfg.ps1 -Mode backup|restore|check [-Store <dir>]

  The test copy writes the account's cs2_machine_convars.vcfg within 30 s of starting, and the main install shares
  it, dev convars included. So: backup before a run, restore after (refused while CS2 runs), check to compare.
  Default store: out\steamcfg-backup in this checkout. A backup refuses a store that holds one; a restore that worked
  deletes it. Files the game added since the backup are listed, not deleted.
#>
param(
    [Parameter(Mandatory)] [ValidateSet('backup', 'restore', 'check')] [string]$Mode,
    [string]$Store = ''
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common.psm1') -Force
if (-not $Store) { $Store = Join-Path $Repo 'out\steamcfg-backup' }
if (-not (Invoke-SteamCfg $Mode $Store)) { exit 1 }
