<#
.SYNOPSIS
  Captures only the CS2 test copy's window to a PNG.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\capture.ps1 -OutFile shot.png [-GameRoot <copy>]
#>
param([Parameter(Mandatory)] [string]$OutFile, [string]$GameRoot = '')

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common.psm1') -Force
$proc = Get-TestCopyProcess (Get-TestCopy $GameRoot) | Select-Object -First 1
if (-not $proc) { throw 'the test copy is not running' }
& python -I (Join-Path $PSScriptRoot 'drive.py') --shot $proc.Id (Get-FullPath $OutFile)
exit $LASTEXITCODE
