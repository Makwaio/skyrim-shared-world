# What try.ps1 and released.ps1 share: clicking, pictures and the stand-ins for Steam and Skyrim.
# Only on a throwaway Windows (GitHub's): it writes in the registry.
if (-not $env:GITHUB_ACTIONS) { throw 'Only for GitHub Actions' }
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
New-Item -ItemType Directory -Force shots, tmp | Out-Null
$root = (Get-Location).Path
$script:bad = 0
function Check($what, $ok) { if ($ok) { "  ok    $what" } else { $script:bad++; "  WRONG $what" } }
function Shot($name) {
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds; $i = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    $g = [System.Drawing.Graphics]::FromImage($i); $g.CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size); $i.Save("$root\shots\$name.png"); $g.Dispose(); $i.Dispose()
}
Add-Type -TypeDefinition @'
using System; using System.Text; using System.Runtime.InteropServices;
public static class Win {
  [DllImport("user32.dll")] static extern bool EnumWindows(P p, IntPtr l); [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr w, P p, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr w, StringBuilder s, int n); [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w, out R r); [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y); [DllImport("user32.dll")] static extern void mouse_event(uint f, uint x, uint y, uint d, IntPtr e);
  struct R { public int L, T, Rr, B; }
  public static void ClickAt(int x, int y) { SetCursorPos(x, y); System.Threading.Thread.Sleep(200); mouse_event(2, 0, 0, 0, IntPtr.Zero); mouse_event(4, 0, 0, 0, IntPtr.Zero); }
  // The way somebody does it: click on the title
  public static void Click(IntPtr w) { R r; GetWindowRect(w, out r); SetCursorPos((r.L + r.Rr) / 2, r.T + 12); mouse_event(2, 0, 0, 0, IntPtr.Zero); mouse_event(4, 0, 0, 0, IntPtr.Zero); }
  delegate bool P(IntPtr w, IntPtr l);
  static string T(IntPtr w) { var s = new StringBuilder(2000); GetWindowText(w, s, 2000); return s.ToString(); }
  public static string All(string title, out IntPtr found) { IntPtr f = IntPtr.Zero; var o = new StringBuilder();
    EnumWindows((w, l) => { if (IsWindowVisible(w) && T(w).StartsWith(title)) { f = w; o.AppendLine(T(w)); EnumChildWindows(w, (c, k) => { if (IsWindowVisible(c)) o.AppendLine(T(c)); return true; }, IntPtr.Zero); } return true; }, IntPtr.Zero); found = f; return o.ToString(); }
}
'@
function WaitText($text, $seconds = 30) {
    for ($i = 0; $i -lt $seconds * 2; $i++) { $w = [IntPtr]::Zero; $t = [Win]::All('Skyrim Together', [ref]$w); if ($t -match $text) { [Win]::Click($w); Start-Sleep -Milliseconds 400; return $true }; Start-Sleep -Milliseconds 500 }
    "  last text seen: $t" | Out-Host; return $false
}
function Keys($k) { [System.Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds 300 }
function StandIns {
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
    $rc = "#include <windows.h>`r`nVS_VERSION_INFO VERSIONINFO`r`nFILEVERSION 1,7,104,0`r`nFILEOS 4`r`nFILETYPE 1`r`nBEGIN`r`nBLOCK `"StringFileInfo`"`r`nBEGIN`r`nBLOCK `"040904b0`"`r`nBEGIN`r`nVALUE `"FileVersion`",`"x`"`r`nEND`r`nEND`r`nBLOCK `"VarFileInfo`"`r`nBEGIN`r`nVALUE `"Translation`",0x409,1200`r`nEND`r`nEND`r`n"
    [IO.File]::WriteAllText("$root\tmp\v.rc", $rc)
    $b = "@echo off`r`ncall `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul`r`ncd /d $root\tmp`r`nrc /nologo v.rc`r`ncl /nologo /EHsc /MT /D_CRT_SECURE_NO_WARNINGS ..\Installer\test\fakegame.cpp /Fefakegame.exe user32.lib`r`ncl /nologo /EHsc /MT ..\Installer\test\fakesteam.cpp /Festeam.exe advapi32.lib user32.lib`r`ncl /nologo /EHsc /MT ..\Installer\test\fakesteam.cpp v.res /FeSkyrimSE.exe advapi32.lib user32.lib`r`n"
    [IO.File]::WriteAllText("$root\tmp\b.bat", $b); cmd /c tmp\b.bat 
}
function SteamKeys {
    New-Item -Force 'HKCU:\Software\Valve\Steam' | Out-Null
    Set-ItemProperty 'HKCU:\Software\Valve\Steam' SteamPath 'c:/program files (x86)/steam'; Set-ItemProperty 'HKCU:\Software\Valve\Steam' SteamExe 'c:/program files (x86)/steam/steam.exe'
    New-Item -Force 'HKCU:\Software\Classes\steam\shell\open\command' | Out-Null; Set-ItemProperty 'HKCU:\Software\Classes\steam' 'URL Protocol' ''; Set-ItemProperty 'HKCU:\Software\Classes\steam\shell\open\command' '(default)' 'cmd.exe /c exit'
}
