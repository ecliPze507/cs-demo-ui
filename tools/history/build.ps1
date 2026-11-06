<#
.SYNOPSIS
  Builds hud-history.exe, the same bytes on any machine: the Go toolchain pinned in tools\pins.txt, fixed flags, no
  paths or build IDs. tools\build.ps1 runs it between the plugin and the launcher.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\history\build.ps1 [-Out <path>]

  Default output: out\history\hud-history.exe. The launcher build embeds its SHA-256 and copies it next to
  hud-launcher.exe, so build this before the launcher.

  No network code: demoinfocs-golang's NewParser checks whether its reader is a live CSTV broadcast
  (pkg/demoinfocs/cstv, an HTTP client), and that one check links net/http. The build leaves it out: through a go.mod
  of its own (Go's -modfile), it replaces the module with a copy whose parser.go lacks the check, made here from the
  checked original. A demo file is read exactly as before. The build then fails if any net package is still in it.
#>
param([string]$Out = '')

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '..\common.psm1') -Force
$here = $PSScriptRoot
$root = $Repo
if (-not $Out) { $Out = Join-Path $root 'out\history\hud-history.exe' }
$Out = [IO.Path]::GetFullPath($Out)

$toolchain = Get-Pin go_toolchain
$parserModule = 'github.com/markus-wa/demoinfocs-golang/v6'
# pkg/demoinfocs/parser.go of v6.0.0-rc.1. Another version needs its own look at the patch below.
$parserSha256 = 'cfa9210066c7358fef1f4938fa5b460c425a3abf726dc2bc6b4fe714f63eed31'
$cut = @(
    "`t`"github.com/markus-wa/demoinfocs-golang/v6/pkg/demoinfocs/cstv`"`n",
    "`tif _, ok := demostream.(*cstv.Reader); ok {`n`t`tcfg.Format = config.FormatCSTVBroadcast`n`t}`n`n"
)

function Invoke-Go {
    & go @args
    if ($LASTEXITCODE) { throw "go $($args -join ' ') failed ($LASTEXITCODE)" }
}

$settings = [ordered]@{
    GOTOOLCHAIN = $toolchain; CGO_ENABLED = '0'; GOOS = 'windows'; GOARCH = 'amd64'; GOAMD64 = 'v1'
    GOFLAGS = '-mod=readonly'; GOEXPERIMENT = ''
}
$saved = @{}
foreach ($name in $settings.Keys) {
    $saved[$name] = [Environment]::GetEnvironmentVariable($name)
    [Environment]::SetEnvironmentVariable($name, $(if ($settings[$name]) { $settings[$name] } else { $null }))
}
Push-Location $here
try {
    $version = (& go env GOVERSION)
    if ($version -ne $toolchain) { throw "Go is $version, not $toolchain" }

    # Every module as go.sum has it, the parser's source included.
    Invoke-Go mod download
    Invoke-Go mod verify

    $work = Join-Path $root 'out\obj\history'
    $copy = Join-Path $work 'demoinfocs-golang'
    if (Test-Path $copy) { Remove-Item $copy -Recurse -Force }
    New-Item -ItemType Directory -Force $work | Out-Null
    Copy-Item (& go list -m -f '{{.Dir}}' $parserModule) $copy -Recurse
    Get-ChildItem $copy -Recurse -File | ForEach-Object { $_.IsReadOnly = $false }
    $parser = Join-Path $copy 'pkg\demoinfocs\parser.go'
    $hash = (Get-FileHash $parser -Algorithm SHA256).Hash.ToLower()
    if ($hash -ne $parserSha256) { throw "$parser has SHA-256 $hash, not ${parserSha256}: check the patch for this version" }
    $text = [IO.File]::ReadAllText($parser)
    foreach ($piece in $cut) {
        $at = $text.IndexOf($piece, [StringComparison]::Ordinal)
        if ($at -lt 0 -or $text.IndexOf($piece, $at + 1, [StringComparison]::Ordinal) -ge 0) {
            throw "parser.go doesn't hold this exactly once: $piece"
        }
        $text = $text.Remove($at, $piece.Length)
    }
    $utf8 = New-Object Text.UTF8Encoding($false)
    [IO.File]::WriteAllText($parser, $text, $utf8)
    $modFile = Join-Path $work 'go.mod'
    # Relative to this folder, so the build info names no folder of this machine.
    $replacement = (Resolve-Path -Relative $copy) -replace '\\', '/'
    $mod = [IO.File]::ReadAllText((Join-Path $here 'go.mod')).TrimEnd() + "`n`nreplace $parserModule => $replacement`n"
    [IO.File]::WriteAllText($modFile, $mod, $utf8)
    Copy-Item (Join-Path $here 'go.sum') (Join-Path $work 'go.sum') -Force

    $network = @(& go list "-modfile=$modFile" -deps . | Where-Object { $_ -eq 'net' -or $_ -like 'net/*' -or $_ -like '*/cstv' })
    if ($LASTEXITCODE) { throw 'go list failed' }
    if ($network) { throw "hud-history.exe would contain network code: $($network -join ', ')" }

    New-Item -ItemType Directory -Force (Split-Path $Out) | Out-Null
    Invoke-Go build "-modfile=$modFile" -trimpath -buildvcs=false '-ldflags=-s -w -buildid=' -o $Out .
} finally {
    Pop-Location
    foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
}
$item = Get-Item $Out
'{0}  {1:N0} bytes  {2}' -f $item.FullName, $item.Length, (Get-FileHash $Out -Algorithm SHA256).Hash.ToLower()
