<#
.SYNOPSIS
  Captures only the CS2 TEST COPY's window to a PNG (PrintWindow with full-content rendering), never the rest of the
  screen. For a screenshot outside a drive.py steps file, which has its own "shot" step.

    powershell -NoProfile -ExecutionPolicy Bypass -File tools\ingame\capture.ps1 -OutFile shot.png [-GameRoot <copy>]
#>
param([Parameter(Mandatory)] [string]$OutFile, [string]$GameRoot = '')

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
$GameRoot = Resolve-GameRoot $GameRoot
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Win {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
}
'@
[Win]::SetProcessDPIAware() | Out-Null
$proc = Get-TestCopyProcess $GameRoot | Select-Object -First 1
if (-not $proc) { throw 'the test copy is not running' }
$hwnd = (Get-Process -Id $proc.ProcessId).MainWindowHandle
if ($hwnd -eq [IntPtr]::Zero) { throw 'CS2 has no main window yet' }
$r = New-Object Win+RECT
[Win]::GetClientRect($hwnd, [ref]$r) | Out-Null
$w = $r.Right - $r.Left
$h = $r.Bottom - $r.Top
$bmp = New-Object System.Drawing.Bitmap $w, $h
$g = [System.Drawing.Graphics]::FromImage($bmp)
$hdc = $g.GetHdc()
# 1 = PW_CLIENTONLY, 2 = PW_RENDERFULLCONTENT (needed for DirectX content)
$ok = [Win]::PrintWindow($hwnd, $hdc, 3)
$g.ReleaseHdc($hdc)
$g.Dispose()
$OutFile = [IO.Path]::GetFullPath($OutFile)
$bmp.Save($OutFile, [System.Drawing.Imaging.ImageFormat]::Png)
$bmp.Dispose()
"captured ${w}x${h} ok=$ok -> $OutFile"
