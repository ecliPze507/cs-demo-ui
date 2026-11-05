<#
.SYNOPSIS
  Packages a release from out\launcher-Release (build the plugin, then tools\history\build.ps1, then the launcher with
  -p:HudVersion=<version>):

    dist\cs-demo-ui-<version>-windows-x64.zip   hud-launcher.exe, server.dll, hud-history.exe, README.txt,
                                                THIRD-PARTY-NOTICES.md, LICENSE
    dist\cs-demo-ui-<version>-symbols.zip       the PDBs, for crash reports
    dist\cs-demo-ui-<version>.cdx.json          CycloneDX SBOM of the third-party code inside
    dist\SHA256SUMS.txt                         sha256sum format

  and the release notes (not an asset) at -NotesPath. Zip entries get the commit's timestamp and a fixed order, so the
  same binaries always give the same zip.

.EXAMPLE
  powershell -NoProfile -File tools\package_release.ps1 -Version 0.1.0-rc.1
#>
param(
    [Parameter(Mandatory)] [string]$Version,
    [string]$Out = '',
    [string]$NotesPath = '',
    # The release workflow attests the files (public repository only); the notes and README.txt then say how to verify
    # them. Without it, both leave the gh attestation check out.
    [switch]$Attested
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Out) { $Out = Join-Path $root 'dist' }
if (-not $NotesPath) { $NotesPath = Join-Path $root 'out\release-notes.md' }
if ($Version -notmatch '^\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?$') { throw "Version '$Version' isn't x.y.z or x.y.z-suffix" }
Add-Type -AssemblyName System.IO.Compression

$build = Join-Path $root 'out\launcher-Release'
$exe = Join-Path $build 'hud-launcher.exe'
$dll = Join-Path $build 'server.dll'
$history = Join-Path $build 'hud-history.exe'
foreach ($file in $exe, $dll, $history, (Join-Path $build 'hud-launcher.pdb'), (Join-Path $root 'out\plugin-hud-Release\server.pdb')) {
    if (-not (Test-Path $file)) { throw "$file is missing: build the plugin, tools\history\build.ps1 and the launcher first" }
}

# The launcher must carry this version and accept exactly this server.dll and hud-history.exe.
$dllHash = (Get-FileHash $dll -Algorithm SHA256).Hash.ToLower()
$exeHash = (Get-FileHash $exe -Algorithm SHA256).Hash.ToLower()
$historyHash = (Get-FileHash $history -Algorithm SHA256).Hash.ToLower()
$reported = (& $exe --version) -join "`n"
if ($reported -notmatch "(?m)^cs-demo-ui $([regex]::Escape($Version))$") { throw "hud-launcher.exe reports '$reported', not version $Version" }
if ($reported -notmatch "server\.dll with SHA-256 $dllHash") { throw "hud-launcher.exe doesn't accept the server.dll next to it" }
if ($reported -notmatch "hud-history\.exe with SHA-256 $historyHash") { throw "hud-launcher.exe doesn't run the hud-history.exe next to it" }

# Fixed timestamp for zip entries: the commit's (zip times have 2 s resolution and start in 1980).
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

# README.txt with the version filled in, Windows line endings for Notepad.
$readme = (Get-Content (Join-Path $root 'docs\release-readme.txt') -Raw).Replace('{VERSION}', $Version)
$readme = $readme.Replace("`r`n", "`n")
if (-not $Attested) {
    $check = "- With the GitHub CLI:`n  gh attestation verify server.dll -R kauffinger/cs-demo-ui`n"
    if (-not $readme.Contains($check)) { throw 'release-readme.txt no longer has the attestation check to leave out' }
    $readme = $readme.Replace($check, '')
}
$readme = $readme.Replace("`n", "`r`n")
[IO.File]::WriteAllText((Join-Path $stage 'README.txt'), $readme, (New-Object Text.UTF8Encoding($false)))

$name = "cs-demo-ui-$Version"
$package = @{
    'hud-launcher.exe'       = $exe
    'server.dll'             = $dll
    'hud-history.exe'        = $history
    'README.txt'             = (Join-Path $stage 'README.txt')
    'THIRD-PARTY-NOTICES.md' = (Join-Path $root 'THIRD-PARTY-NOTICES.md')
}
if (Test-Path (Join-Path $root 'LICENSE')) { $package['LICENSE'] = Join-Path $root 'LICENSE' }
New-Zip (Join-Path $Out "$name-windows-x64.zip") "$name-windows-x64" $package
New-Zip (Join-Path $Out "$name-symbols.zip") "$name-symbols" @{
    'hud-launcher.pdb' = (Join-Path $build 'hud-launcher.pdb')
    'server.pdb'       = (Join-Path $root 'out\plugin-hud-Release\server.pdb')
}
& python -I (Join-Path $root 'tools\third_party.py') sbom --version $Version --output (Join-Path $Out "$name.cdx.json")
if ($LASTEXITCODE) { throw 'SBOM generation failed' }
Remove-Item $stage -Recurse -Force

$sums = foreach ($file in Get-ChildItem $Out -File | Sort-Object Name) {
    "$((Get-FileHash $file.FullName -Algorithm SHA256).Hash.ToLower())  $($file.Name)"
}
[IO.File]::WriteAllText((Join-Path $Out 'SHA256SUMS.txt'), ($sums -join "`n") + "`n")

# Release notes: what's in it, and what built it.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msvc = 'unknown'
if (Test-Path $vswhere) {
    # -products * also finds a Build Tools-only install.
    $vs = & $vswhere -latest -products * -property installationPath | Select-Object -First 1
    $msvcFile = if ($vs) { Join-Path $vs 'VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt' } else { '' }
    if ($msvcFile -and (Test-Path $msvcFile)) { $msvc = (Get-Content $msvcFile -Raw).Trim() }
}
$sdk = (Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\Lib" -Directory -ErrorAction SilentlyContinue |
    Sort-Object { [version]$_.Name } | Select-Object -Last 1).Name
$image = if ($env:ImageOS) { "$env:ImageOS $env:ImageVersion" } else { 'not a GitHub runner' }
$weapons = [regex]::Match((Get-Content (Join-Path $root 'plugin\cs2-server-plugin\hud_weapon_speeds.generated.h') -Raw),
    'kHudWeaponDataSource = "([^"]+)"').Groups[1].Value
# The Go that built hud-history.exe, from its own build info.
$goVersion = 'unknown'
if (Get-Command go -ErrorAction SilentlyContinue) {
    $line = (& go version $history) -join ''
    if ($line -match ': (go\S+)$') { $goVersion = $Matches[1] }
}

$notes = @(
    "Unzip **$name-windows-x64.zip**, start Steam, and drag a ``.dem`` file onto ``hud-launcher.exe``. Keep its window open while you watch; it removes the plugin when CS2 closes. ``README.txt`` inside has the details."
    ''
    '### Files'
    ''
    "- ``server.dll``: ``$dllHash``"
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
        'gh attestation verify server.dll -R kauffinger/cs-demo-ui'
        '```'
        ''
    )
}
$notes += @(
    '### Built from'
    ''
    "- Commit ``$commit``"
    "- Runner image: $image"
    "- MSVC $msvc, Windows SDK $sdk, Go $($goVersion -replace '^go', '') (hud-history.exe)"
    "- Weapon data: $weapons"
    ''
    'The build runs twice, in two folders, and both must give identical binaries. See [docs/code-signing.md](https://github.com/kauffinger/cs-demo-ui/blob/main/docs/code-signing.md).'
)
New-Item -ItemType Directory (Split-Path $NotesPath) -Force | Out-Null
[IO.File]::WriteAllText($NotesPath, ($notes -join "`n") + "`n")

Get-ChildItem $Out | ForEach-Object { '{0,10:N0}  {1}' -f $_.Length, $_.Name }
"notes: $NotesPath"
