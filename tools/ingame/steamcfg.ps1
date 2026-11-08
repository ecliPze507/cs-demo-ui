<#
.SYNOPSIS
  Backs up, restores or checks the Steam account's CS2 cfg folders (userdata\<id>\730\local\cfg), byte for byte.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\steamcfg.ps1 -Mode backup|restore|check [-Store <dir>]

  The test copy writes the account's cs2_machine_convars.vcfg, which the main install shares: back up before a run,
  restore after. Default store: out\steamcfg-backup. Restore lists files added since the backup but keeps them.
#>
param(
    [Parameter(Mandatory)] [ValidateSet('backup', 'restore', 'check')] [string]$Mode,
    [string]$Store = ''
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common.psm1') -Force
if (-not $Store) { $Store = Join-Path $Repo 'out\steamcfg-backup' }
if (-not (Invoke-SteamCfg $Mode $Store)) { exit 1 }
