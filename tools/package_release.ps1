<#
.SYNOPSIS
  Packages a release from out\launcher-Release, built by tools\build.ps1 -Version <version>:

    dist\cs-demo-ui-windows-x64.zip             cs-demo-ui.exe, hud-launcher.exe, server.dll, hud-csgo.dll,
                                                hud-history.exe, README.txt, THIRD-PARTY-NOTICES.md, LICENSE, in a
                                                cs-demo-ui-<version>-windows-x64 folder
    dist\cs-demo-ui-<version>-symbols.zip       the PDBs
    dist\cs-demo-ui-<version>.cdx.json          CycloneDX SBOM
    dist\SHA256SUMS.txt

  and the release notes at -NotesPath. The same binaries always give the same zip. The program's zip has the same name
  in every release, so .../releases/latest/download/cs-demo-ui-windows-x64.zip is always the latest (the site's link).

.EXAMPLE
  powershell -NoProfile -File tools\package_release.ps1 -Version 0.1.0-rc.1
#>
param(
    [Parameter(Mandatory)] [string]$Version,
    [string]$Out = '',
    [string]$NotesPath = '',
    # The notes and README.txt say how to verify the attestations.
    [switch]$Attested
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
$root = $Repo
if (-not $Out) { $Out = Join-Path $root 'dist' }
if (-not $NotesPath) { $NotesPath = Join-Path $root 'out\release-notes.md' }
# Not $repo: PowerShell names ignore case, and $Repo is the checkout.
$gitHubRepo = 'kauffinger/cs-demo-ui'
Add-Type -AssemblyName System.IO.Compression

$build = Join-Path $root 'out\launcher-Release'
$exe = Join-Path $build 'hud-launcher.exe'
$window = Join-Path $build 'cs-demo-ui.exe'
$dll = Join-Path $build 'server.dll'
$csgoDll = Join-Path $build 'hud-csgo.dll'
$csgoPdb = Join-Path $root 'out\csgo-plugin-Release\hud-csgo.pdb'
$history = Join-Path $build 'hud-history.exe'
$buildInfo = Join-Path $root 'out\build-info.json'
foreach ($file in $window, (Join-Path $build 'cs-demo-ui.pdb'), $exe, $dll, $csgoDll, $history, (Join-Path $build 'hud-launcher.pdb'), (Join-Path $root 'out\plugin-hud-Release\server.pdb'), $csgoPdb, $buildInfo) {
    if (-not (Test-Path $file)) { throw "$file is missing: build with tools\build.ps1 -Version $Version first" }
}

Assert-LauncherHashes $exe $Version | Out-Null
Assert-WindowHash $window $Version | Out-Null
$windowHash = (Get-FileHash $window -Algorithm SHA256).Hash.ToLower()
$dllHash = (Get-FileHash $dll -Algorithm SHA256).Hash.ToLower()
$csgoHash = (Get-FileHash $csgoDll -Algorithm SHA256).Hash.ToLower()
$exeHash = (Get-FileHash $exe -Algorithm SHA256).Hash.ToLower()
$historyHash = (Get-FileHash $history -Algorithm SHA256).Hash.ToLower()

# Zip times have 2 s resolution.
$commit = (git -C $root rev-parse HEAD).Trim()
$epoch = [long](git -C $root log -1 --format=%ct HEAD)
$time = [DateTimeOffset]::FromUnixTimeSeconds($epoch - ($epoch % 2))

function New-Zip([string]$path, [string]$folder, [hashtable]$files) {
    $names = [string[]]$files.Keys
    [Array]::Sort($names, [StringComparer]::Ordinal)
    $stream = [IO.File]::Open($path, [IO.FileMode]::Create)
    $zip = New-Object IO.Compression.ZipArchive($stream, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $names) {
            $entry = $zip.CreateEntry("$folder/$name", [IO.Compression.CompressionLevel]::Optimal)
            $entry.LastWriteTime = $time
            $source = [IO.File]::OpenRead($files[$name])
            $target = $entry.Open()
            $source.CopyTo($target)
            $target.Dispose()
            $source.Dispose()
        }
    } finally {
        $zip.Dispose()
        $stream.Dispose()
    }
}

if (Test-Path $Out) { Remove-Item $Out -Recurse -Force }
New-Item -ItemType Directory $Out | Out-Null
$stage = Join-Path $root 'out\release-stage'
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory $stage | Out-Null

$readme = (Get-Content (Join-Path $root 'docs\release-readme.txt') -Raw).Replace("`r`n", "`n")
$check = if ($Attested) { "- With the GitHub CLI:`n  gh attestation verify server.dll -R $gitHubRepo`n" } else { '' }
if (-not $readme.Contains("{ATTESTATION}`n")) { throw 'release-readme.txt has no {ATTESTATION} line' }
$readme = $readme.Replace('{VERSION}', $Version).Replace("{ATTESTATION}`n", $check).Replace("`n", "`r`n")
[IO.File]::WriteAllText((Join-Path $stage 'README.txt'), $readme, (New-Object Text.UTF8Encoding($false)))

$name = "cs-demo-ui-$Version"
$programZip = 'cs-demo-ui-windows-x64.zip'
New-Zip (Join-Path $Out $programZip) "$name-windows-x64" @{
    'cs-demo-ui.exe'         = $window
    'hud-launcher.exe'       = $exe
    'server.dll'             = $dll
    'hud-csgo.dll'           = $csgoDll
    'hud-history.exe'        = $history
    'README.txt'             = (Join-Path $stage 'README.txt')
    'THIRD-PARTY-NOTICES.md' = (Join-Path $root 'THIRD-PARTY-NOTICES.md')
    'LICENSE'                = (Join-Path $root 'LICENSE')
}
New-Zip (Join-Path $Out "$name-symbols.zip") "$name-symbols" @{
    'cs-demo-ui.pdb'   = (Join-Path $build 'cs-demo-ui.pdb')
    'hud-launcher.pdb' = (Join-Path $build 'hud-launcher.pdb')
    'server.pdb'       = (Join-Path $root 'out\plugin-hud-Release\server.pdb')
    'hud-csgo.pdb'     = $csgoPdb
}
& python -I (Join-Path $root 'tools\third_party.py') sbom --version $Version --output (Join-Path $Out "$name.cdx.json")
if ($LASTEXITCODE) { throw 'SBOM generation failed' }
Remove-Item $stage -Recurse -Force

$sums = foreach ($file in Get-ChildItem $Out -File | Sort-Object Name) {
    "$((Get-FileHash $file.FullName -Algorithm SHA256).Hash.ToLower())  $($file.Name)"
}
[IO.File]::WriteAllText((Join-Path $Out 'SHA256SUMS.txt'), ($sums -join "`n") + "`n")

$built = Get-Content $buildInfo -Raw | ConvertFrom-Json
$image = if ($env:ImageOS) { "$env:ImageOS $env:ImageVersion" } else { 'not a GitHub runner' }
$weapons = [regex]::Match((Get-Content (Join-Path $root 'plugin\cs2-server-plugin\hud_weapon_speeds.generated.h') -Raw),
    'kHudWeaponDataSource = "([^"]+)"').Groups[1].Value
if (-not $weapons) { throw 'hud_weapon_speeds.generated.h has no kHudWeaponDataSource' }

$notes = @(
    "Unzip **$programZip**, start Steam, and open ``cs-demo-ui.exe``, or drag a ``.dem`` file onto it. It removes the plugin when the game closes. CS:GO demos play in CS:GO Legacy. ``README.txt`` inside has the details."
    ''
    '### Files'
    ''
    "- ``server.dll``: ``$dllHash``"
    "- ``hud-csgo.dll``: ``$csgoHash``"
    "- ``cs-demo-ui.exe``: ``$windowHash``"
    "- ``hud-launcher.exe``: ``$exeHash``"
    "- ``hud-history.exe``: ``$historyHash``"
    '- Every file on this page: `SHA256SUMS.txt`'
    ''
)
if ($Attested) {
    $notes += @(
        'Each file has a GitHub build attestation:'
        ''
        '```bash'
        "gh attestation verify server.dll -R $gitHubRepo"
        '```'
        ''
    )
}
$notes += @(
    '### Built from'
    ''
    "- Commit ``$commit``"
    "- Runner image: $image"
    "- MSVC $($built.msvc), Windows SDK $($built.windowsSdk), Go $($built.go -replace '^go', '') (hud-history.exe)"
    "- Weapon data: $weapons"
    ''
    "The build runs twice, in two folders, and both must give identical binaries. See [docs/code-signing.md](https://github.com/$gitHubRepo/blob/main/docs/code-signing.md)."
)
New-Item -ItemType Directory (Split-Path $NotesPath) -Force | Out-Null
[IO.File]::WriteAllText($NotesPath, ($notes -join "`n") + "`n")

Get-ChildItem $Out | ForEach-Object { '{0,10:N0}  {1}' -f $_.Length, $_.Name }
"notes: $NotesPath"
