# Builds the CS:GO spike plugin (32-bit) into out\csgo-plugin.
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$out = Join-Path (Split-Path -Parent $here) 'out\csgo-plugin'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' |
    Select-Object -First 1
if (-not $msbuild) { throw 'no MSBuild' }
& $msbuild (Join-Path $here 'csgo-plugin.vcxproj') /m /nologo /v:minimal /p:Configuration=Release /p:Platform=Win32 `
    "/p:OutDir=$out\\" "/p:IntDir=$out\obj\\" | Where-Object { $_ -notmatch 'LNK4099|C4005|platform\.h|^\s*$' }
if ($LASTEXITCODE -ne 0) { throw "msbuild failed: $LASTEXITCODE" }
"built $out\csdm.dll"
