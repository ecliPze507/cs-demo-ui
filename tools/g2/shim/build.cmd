@echo off
rem Builds g2shim\server.dll (G2 ground truth) with the plugin's copy of the CS2 SDK. Output: out\g2shim\server.dll
setlocal
set ROOT=%~dp0..\..\..
set SDK=%ROOT%\plugin\cs2-server-plugin\deps\s2sdk
set OUT=%ROOT%\out\g2shim
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /LD /O2 /MD /EHsc /std:c++17 /DCOMPILER_MSVC /DCOMPILER_MSVC64 /D_USRDLL /DNDEBUG ^
  /I"%SDK%\public" /I"%SDK%\public\tier0" /I"%SDK%\public\tier1" /I"%SDK%\public\mathlib" ^
  "%~dp0g2shim.cpp" "%SDK%\tier0_perproject\convar.cpp" ^
  /Fo"%OUT%\\" /Fe"%OUT%\server.dll" ^
  /link /LIBPATH:"%SDK%\lib\public\win64" tier0.lib || exit /b 1
