<#
.SYNOPSIS
  Captures only the CS2 TEST COPY's window to a PNG (drive.py's capture: PrintWindow with full-content rendering),
  never the rest of the screen. For a screenshot outside a drive.py steps file, which has its own "shot" step.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\capture.ps1 -OutFile shot.png [-GameRoot <copy>]
#>
param([Parameter(Mandatory)] [string]$OutFile, [string]$GameRoot = '')

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common.psm1') -Force
$proc = Get-TestCopyProcess (Get-TestCopy $GameRoot) | Select-Object -First 1
if (-not $proc) { throw 'the test copy is not running' }
& python -I (Join-Path $PSScriptRoot 'drive.py') --shot $proc.Id (Get-FullPath $OutFile)
exit $LASTEXITCODE
