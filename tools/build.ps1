<#
.SYNOPSIS
  Builds everything in the right order and runs the unit tests. CI runs this script: build.yml with -Ci,
  release.yml with -Version, build-upstream.yml with -Upstream.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\build.ps1 [-Ci] [-Clean] [-NoTests] [-Version <x.y.z>]
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\build.ps1 -Upstream [-Clean]

  Default: plugin, history reader, launcher (it embeds the SHA-256 of that server.dll and hud-history.exe), unit tests.
  -Ci adds the formatting checks, go vet/test, the no-networking import check, THIRD-PARTY-NOTICES.md, the panel
  preview, the Python tests, the reference parser and the shot report.
  -Clean rebuilds from nothing: only a clean build gives the same DLL hashes as CI.
  -NoTests skips building and running the unit tests.
  -Version: the launcher's version, x.y.z or x.y.z-suffix (release.yml takes it from the tag). Without it: "dev".
  -Upstream builds only the plugin as upstream CS Demo Manager builds it (HudMinimal=false), into
  out\plugin-upstream-Release, e.g. for testbench.ps1 -Flavour upstream.

  Writes out\build-info.json, the MSVC, Windows SDK and Go versions that built the binaries (for the release notes).
  Works in any git worktree: it fetches missing submodules (doctest, s2sdk...) first, and -Ci installs the pinned
  clang-format where tools\format.py finds it.
  Stops at the first failing step and prints a summary with each step's time and the binaries' hashes.
#>
param(
    [switch]$Ci,
    [switch]$Clean,
    [switch]$NoTests,
    [string]$Version = '',
    [switch]$Upstream
)

$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'common.psm1') -Force
$root = $Repo
Set-Location $root
if ($Upstream -and ($Ci -or $Version)) { throw '-Upstream builds only the plugin: no -Ci or -Version with it' }
if ($Version -and $Version -notmatch '^\d+\.\d+\.\d+(-[0-9A-Za-z.]+)?$') { throw "Version '$Version' isn't x.y.z or x.y.z-suffix" }
$env:GOTOOLCHAIN = Get-Pin go_toolchain
$env:GOFLAGS = '-mod=readonly'

$results = New-Object System.Collections.Generic.List[string]
$started = Get-Date
$binaries = if ($Upstream) { @('out\plugin-upstream-Release\server.dll') } else {
    @('out\plugin-hud-Release\server.dll', 'out\launcher-Release\hud-history.exe', 'out\launcher-Release\hud-launcher.exe')
}
$buildInfo = Join-Path $root 'out\build-info.json'

function Summary {
    ''
    '===== SUMMARY ====='
    $results
    foreach ($binary in $binaries) {
        if (Test-Path $binary) { '{0}  {1}' -f (Get-FileHash $binary).Hash.Substring(0, 8), $binary }
    }
    if (-not $Upstream -and (Test-Path $buildInfo)) { (Get-Content $buildInfo -Raw | ConvertFrom-Json) | Format-List | Out-String }
    'total {0:N0} s' -f ((Get-Date) - $started).TotalSeconds
}

function Step([string]$Name, [scriptblock]$Body) {
    "===== $Name"
    $start = Get-Date
    $global:LASTEXITCODE = 0
    try {
        & $Body
        if ($LASTEXITCODE) { throw "exit code $LASTEXITCODE" }
    } catch {
        $results.Add("FAIL  $Name : $_")
        Summary
        exit 1
    }
    $results.Add(('PASS  {0}  ({1:N0} s)' -f $Name, ((Get-Date) - $start).TotalSeconds))
}

# -products *: vswhere lists only full Visual Studio installs by default, not the Build Tools.
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath | Select-Object -First 1
$msbuild = if ($vs) { Join-Path $vs 'MSBuild\Current\Bin\amd64\MSBuild.exe' }
if (-not $msbuild -or -not (Test-Path $msbuild)) { throw 'MSBuild not found (Visual Studio 2026 or its Build Tools)' }
$target = if ($Clean) { 'Rebuild' } else { 'Build' }
$configuration = @('-p:Configuration=Release', '-p:Platform=x64')

function Build([string]$Project, [string[]]$Properties = @()) {
    & $msbuild $Project "-t:$target" @configuration @Properties -m -v:minimal -nologo
}

# A fresh worktree has no submodules; the builds then fail on doctest/doctest.h or the s2sdk headers.
$missing = @('tests\deps\doctest\doctest\doctest.h', 'plugin\cs2-server-plugin\deps\s2sdk\public') |
    Where-Object { -not (Test-Path $_) }
if ($missing) {
    # Not --recursive: a nested protobuf checkout fails there on Windows' path length limit, and the build needs none.
    Step 'submodules' { git submodule update --init }
}

if ($Upstream) {
    Step 'plugin (upstream)' { Build 'plugin\cs2-server-plugin.sln' '-p:HudMinimal=false' }
    Summary
    exit 0
}

if ($Ci) {
    Step 'format C++' { python -I tools\format.py --check --install }
    Step 'gofmt' {
        $unformatted = gofmt -l tools\history tools\reference tools\shotreport tools\g2\match
        if ($unformatted) { throw "run gofmt -w on: $unformatted" }
    }
}

Step 'plugin' { Build 'plugin\cs2-server-plugin.sln' }

if ($Ci) {
    Step 'history: go vet, go test' {
        Push-Location tools\history
        try { go vet .; if (-not $LASTEXITCODE) { go test . } } finally { Pop-Location }
    }
}
Step 'history reader' { & powershell -NoProfile -ExecutionPolicy Bypass -File tools\history\build.ps1 }
if ($Ci) { Step 'history: Go modules = notices' { python -I tools\third_party.py go-check out\history\hud-history.exe } }

Step 'launcher' {
    Build 'launcher\launcher.vcxproj' @(if ($Version) { "-p:HudVersion=$Version" })
    if (-not $LASTEXITCODE) { Assert-LauncherHashes out\launcher-Release\hud-launcher.exe $(if ($Version) { $Version } else { 'dev' }) }
}

Step 'build info' {
    # What MSBuild resolves for the launcher: the toolset and the Windows SDK it compiled with.
    $properties = (& $msbuild launcher\launcher.vcxproj @configuration -getProperty:VCToolsVersion `
            -getProperty:TargetPlatformVersion -nologo | Out-String | ConvertFrom-Json).Properties
    $go = (& go version out\history\hud-history.exe) -join ''
    if ($go -notmatch ': (go\S+)$') { throw "no Go version in: $go" }
    $info = [ordered]@{ msvc = $properties.VCToolsVersion; windowsSdk = $properties.TargetPlatformVersion; go = $Matches[1] }
    [IO.File]::WriteAllText($buildInfo, ($info | ConvertTo-Json) + "`n")
}

if ($Ci) {
    Step 'imports (no networking)' {
        $msvc = (Get-Content $buildInfo -Raw | ConvertFrom-Json).msvc
        $dumpbin = Join-Path $vs "VC\Tools\MSVC\$msvc\bin\Hostx64\x64\dumpbin.exe"
        foreach ($binary in $binaries) {
            $deps = & $dumpbin /nologo /dependents $binary
            if ($LASTEXITCODE) { throw "dumpbin exited with $LASTEXITCODE on $binary" }
            if ($deps -match '(?i)ws2_32|wsock32|winhttp|wininet|urlmon') { throw "$binary links a networking library" }
        }
    }
    Step 'no build folder in the binaries' {
        # A path such as an assert's __FILE__ makes the bytes depend on where the repository is checked out.
        $latin1 = [Text.Encoding]::GetEncoding(28591)  # one char a byte, so any offset is searched
        $paths = @($root, $latin1.GetString([Text.Encoding]::Unicode.GetBytes($root)))
        foreach ($binary in $binaries) {
            $text = $latin1.GetString([IO.File]::ReadAllBytes((Join-Path $root $binary)))
            foreach ($path in $paths) {
                if ($text.IndexOf($path, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw "$binary holds the build folder" }
            }
        }
    }
    Step 'THIRD-PARTY-NOTICES.md' { python -I tools\third_party.py notices --check }
}

if (-not $NoTests) {
    Step 'unit tests: build' { Build 'tests\tests.vcxproj' }
    Step 'unit tests: run' { & out\tests-Release\hud_tests.exe }
}

if ($Ci) {
    Step 'panel preview' { Build 'tools\hud_preview\hud_preview.vcxproj' }
    Step 'Python tests' { python -I -m unittest discover -s tools -p 'test_*.py' }
    Step 'reference parser' {
        Push-Location tools\reference
        try { go vet .; if (-not $LASTEXITCODE) { go build -o ..\..\out\reference\reference.exe . } } finally { Pop-Location }
    }
    Step 'shot report' {
        Push-Location tools\shotreport
        try {
            go vet .
            if (-not $LASTEXITCODE) { go test . }
            if (-not $LASTEXITCODE) { go build -o ..\..\out\shotreport\shotreport.exe . }
        } finally { Pop-Location }
    }
}

Summary
