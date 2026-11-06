<#
.SYNOPSIS
  Builds everything in the right order and runs the unit tests. -Ci runs every step of .github/workflows/build.yml.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\build.ps1 [-Ci] [-Clean] [-NoTests]

  Default: plugin, history reader, launcher (it embeds the SHA-256 of that server.dll and hud-history.exe), unit tests.
  -Ci adds the formatting checks, go vet/test, the no-networking import check, THIRD-PARTY-NOTICES.md, the panel
  preview, the Python tests, the reference parser and the shot report.
  -Clean rebuilds from nothing: only a clean build gives the same DLL hashes as CI.
  -NoTests skips building and running the unit tests.

  Works in any git worktree: it fetches missing submodules (doctest, s2sdk...) first, and -Ci uses the pinned
  clang-format from this checkout's out\clang-format, else the main checkout's, else installs it there.
  Stops at the first failing step and prints a summary with each step's time and the binaries' hashes.
#>
param(
    [switch]$Ci,
    [switch]$Clean,
    [switch]$NoTests
)

$ErrorActionPreference = 'Stop'
# Set here, not as a parameter default: under powershell -File (PS 5.1), $PSScriptRoot is empty there.
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$env:GOTOOLCHAIN = 'go1.27.3'
$env:GOFLAGS = '-mod=readonly'

$results = New-Object System.Collections.Generic.List[string]
$started = Get-Date

function Summary {
    ''
    '===== SUMMARY ====='
    $results
    foreach ($binary in 'out\plugin-hud-Release\server.dll', 'out\launcher-Release\hud-history.exe',
            'out\launcher-Release\hud-launcher.exe') {
        if (Test-Path $binary) { '{0}  {1}' -f (Get-FileHash $binary).Hash.Substring(0, 8), $binary }
    }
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

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
# -products *: the Build Tools install isn't a "product" vswhere lists by default.
$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\amd64\MSBuild.exe' |
    Select-Object -First 1
$vsInstall = & $vswhere -latest -products * -property installationPath
if (-not $msbuild) { throw 'MSBuild not found (VS 2026 Build Tools)' }
$target = if ($Clean) { 'Rebuild' } else { 'Build' }

function Build([string]$Project) {
    & $msbuild $Project "-t:$target" -p:Configuration=Release -p:Platform=x64 -m -v:minimal -nologo
}

# A fresh worktree has no submodules; the builds then fail on doctest/doctest.h or the s2sdk headers.
$missing = @('tests\deps\doctest\doctest\doctest.h', 'plugin\cs2-server-plugin\deps\s2sdk\public') |
    Where-Object { -not (Test-Path $_) }
if ($missing) {
    # Not --recursive: a nested protobuf checkout fails there on Windows' path length limit, and the build needs none.
    Step 'submodules' { git submodule update --init }
}

if ($Ci) {
    Step 'format C++ (clang-format 23)' {
        $clang = Join-Path $root 'out\clang-format\clang_format\data\bin\clang-format.exe'
        if (-not (Test-Path $clang)) {
            # The main checkout is the first line of git worktree list.
            $main = ((git worktree list --porcelain | Select-Object -First 1) -replace '^worktree ', '') -replace '/', '\'
            $clang = Join-Path $main 'out\clang-format\clang_format\data\bin\clang-format.exe'
        }
        if (-not (Test-Path $clang)) {
            python -m pip install --disable-pip-version-check --target out\clang-format --only-binary=:all: `
                --require-hashes -r tools\requirements-format.txt
            if ($LASTEXITCODE) { return }
            $clang = Join-Path $root 'out\clang-format\clang_format\data\bin\clang-format.exe'
        }
        python -I tools\format.py --check --clang-format $clang
    }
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
    Build 'launcher\launcher.vcxproj'
    if (-not $LASTEXITCODE) { & out\launcher-Release\hud-launcher.exe --version }
}

if ($Ci) {
    Step 'imports (no networking)' {
        $dumpbin = Get-ChildItem "$vsInstall\VC\Tools\MSVC\*\bin\Hostx64\x64\dumpbin.exe" | Select-Object -First 1
        foreach ($binary in 'out\plugin-hud-Release\server.dll', 'out\launcher-Release\hud-launcher.exe',
                'out\launcher-Release\hud-history.exe') {
            $deps = & $dumpbin.FullName /nologo /dependents $binary
            if ($deps -match '(?i)ws2_32|wsock32|winhttp|wininet|urlmon') { throw "$binary links a networking library" }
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
