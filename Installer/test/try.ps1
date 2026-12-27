# Runs the installer and the start program for real on a throwaway Windows (GitHub's), with stand-ins for Steam and Skyrim.
# Never on a PC somebody plays on: it writes in the registry and in Documents.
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

'--- stand-ins'
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$rc = "#include <windows.h>`r`nVS_VERSION_INFO VERSIONINFO`r`nFILEVERSION 1,7,104,0`r`nFILEOS 4`r`nFILETYPE 1`r`nBEGIN`r`nBLOCK `"StringFileInfo`"`r`nBEGIN`r`nBLOCK `"040904b0`"`r`nBEGIN`r`nVALUE `"FileVersion`",`"x`"`r`nEND`r`nEND`r`nBLOCK `"VarFileInfo`"`r`nBEGIN`r`nVALUE `"Translation`",0x409,1200`r`nEND`r`nEND`r`n"
[IO.File]::WriteAllText("$root\tmp\v.rc", $rc)
$b = "@echo off`r`ncall `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul`r`ncd /d $root\tmp`r`nrc /nologo v.rc`r`ncl /nologo /EHsc /MT /D_CRT_SECURE_NO_WARNINGS ..\Installer\test\fakegame.cpp /Fefakegame.exe user32.lib`r`ncl /nologo /EHsc /MT ..\Installer\test\fakesteam.cpp /Festeam.exe advapi32.lib user32.lib`r`ncl /nologo /EHsc /MT ..\Installer\test\fakesteam.cpp v.res /FeSkyrimSE.exe advapi32.lib user32.lib`r`n"
[IO.File]::WriteAllText("$root\tmp\b.bat", $b); cmd /c tmp\b.bat | Select-Object -Last 3
$steam = 'C:\Program Files (x86)\Steam'; $lib = "C:\Spiele Zo$([char]0xEB)"; $game = "$lib\steamapps\common\Skyrim Special Edition"; $mod = "$game\Data\SkyrimTogetherReborn"
New-Item -ItemType Directory -Force "$steam\steamapps", "$game\Data" | Out-Null
Copy-Item tmp\steam.exe $steam; Copy-Item tmp\SkyrimSE.exe $game
[IO.File]::WriteAllText("$steam\steamapps\libraryfolders.vdf", "`"libraryfolders`"`n{`n`t`"0`"`n`t{`n`t`t`"path`"`t`t`"C:\\Program Files (x86)\\Steam`"`n`t}`n`t`"1`"`n`t{`n`t`t`"path`"`t`t`"$($lib.Replace('\','\\'))`"`n`t}`n}`n", (New-Object Text.UTF8Encoding $false))
New-Item -Force 'HKCU:\Software\Valve\Steam' | Out-Null
Set-ItemProperty 'HKCU:\Software\Valve\Steam' SteamPath 'c:/program files (x86)/steam'; Set-ItemProperty 'HKCU:\Software\Valve\Steam' SteamExe 'c:/program files (x86)/steam/steam.exe'
New-Item -Force 'HKCU:\Software\Classes\steam\shell\open\command' | Out-Null; Set-ItemProperty 'HKCU:\Software\Classes\steam' 'URL Protocol' ''; Set-ItemProperty 'HKCU:\Software\Classes\steam\shell\open\command' '(default)' 'cmd.exe /c exit'
(New-Object -ComObject Shell.Application).MinimizeAll()
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Skyrim Special Edition'; $desk = [Environment]::GetFolderPath('Desktop'); $common = [Environment]::GetFolderPath('CommonDesktopDirectory')

'--- Defender'
try { $s = Get-MpComputerStatus; "  real time $($s.RealTimeProtectionEnabled), signatures $($s.AntivirusSignatureLastUpdated)" } catch { "  $_" }
try { Update-MpSignature -ErrorAction Stop; '  signatures updated' } catch { "  update: $_" }
$mp = Get-ChildItem 'C:\ProgramData\Microsoft\Windows Defender\Platform\*\MpCmdRun.exe', 'C:\Program Files\Windows Defender\MpCmdRun.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
foreach ($f in "$root\out\SkyrimTogether-Installer.exe", "$root\out\stage\SkyrimTogetherReborn") { $o = & $mp.FullName -Scan -ScanType 3 -File $f -DisableRemediation 2>&1 | Out-String; "  $f"; "  $($o.Trim() -replace "`r?`n", ' | ')"; Check 'Defender finds nothing' ($LASTEXITCODE -eq 0) }

'--- installer, with Skyrim where Steam puts it'
$usual = "$steam\steamapps\common\Skyrim Special Edition"; New-Item -ItemType Directory -Force "$usual\Data" | Out-Null; Copy-Item tmp\SkyrimSE.exe $usual
$setup = Start-Process "$root\out\SkyrimTogether-Installer.exe" -PassThru; Check 'finds it' (WaitText 'Skyrim is here:[\s\S]*Steam.steamapps'); Shot '0-usual'; Keys '{ESC}'
Check 'can be cancelled' ($setup.WaitForExit(8000)); Remove-Item -Recurse -Force $usual
'--- installer, clicked through'
$setup = Start-Process "$root\out\SkyrimTogether-Installer.exe" -ArgumentList "/LOG=$root\shots\setup.txt" -PassThru
Check 'finds Skyrim in the second library, name with a dot letter' (WaitText 'Skyrim is here:[\s\S]*Spiele Zo'); Shot '1-installer'
Keys '{ENTER}'; Start-Sleep 2; Shot '2-installing'
Check 'gets to the end' (WaitText 'Done!' 90); Shot '3-done'
Check 'files are there' ((Get-ChildItem -Recurse -File "$game\Data").Count -gt 500)
Check 'icon on the desktop' ((Test-Path "$desk\Skyrim Together.lnk") -or (Test-Path "$common\Skyrim Together.lnk"))
Copy-Item -Force tmp\fakegame.exe "$mod\SkyrimTogether.exe"

'--- start program, from the last page'
Keys '{ENTER}'
Check 'starts Steam' (WaitText 'Starting Steam' 15); Shot '4-steam'
Check 'wants Skyrim opened once' (WaitText '(?m)^OK\r?$' 25); Shot '5-once'
Keys '{ENTER}'; Check 'waits for it' (WaitText 'Waiting for Skyrim' 10); Shot '6-waiting'
New-Item -ItemType Directory -Force $docs | Out-Null; 'x' | Set-Content "$docs\SkyrimPrefs.ini"
Check 'asks who you are' (WaitText 'Who are you' 25); Shot '7-who'
Keys 'Bob Smith{ENTER}'; Check 'no spaces in a name' (WaitText 'has to be one word' 5); Shot '8-wrong'
Keys '+{HOME}Bob{TAB}pass1'; Shot '8b-filled-in'; Keys '{ENTER}'; Check 'starts the game' (WaitText 'Skyrim is starting' 10); Shot '9-starting'
Start-Sleep 3; $e = "$(Get-Content "$mod\env.txt" -Raw -ErrorAction SilentlyContinue)"; "$e"
Check 'the game knows what to do' ($e -match 'STR_AUTOLOAD=STR_Start' -and $e -match 'STR_AUTOCONNECT=test.example.org:10578' -and $e -match 'STR_PASSWORD=sesame' -and $e -match 'STR_AUTOLOGIN=Bob pass1')
Check 'the starter save is there' (Test-Path "$docs\Saves\STR_Start.ess")
Check 'the game knows where Skyrim is' ((Get-ItemProperty 'HKCU:\Software\TiltedPhoques\TiltedEvolution\Skyrim Special Edition').TitlePath -eq $game)
Start-Sleep 3; $w = [IntPtr]::Zero; Shot '9b-game-window'
Check 'our window is gone once the game has one' (-not [Win]::All('Skyrim Together', [ref]$w)); "  $([Win]::All('Skyrim', [ref]$w) -replace "`r?`n", ' | ')"
Get-Process | Where-Object Name -match 'Skyrim' | ForEach-Object { "  $($_.Id) $($_.Name) $($_.MainWindowHandle) $($_.MainWindowTitle)" }
Start-Sleep 6; Check 'and it closes itself' (-not (Get-Process | Where-Object Name -match 'Play Skyrim')); Shot '9c-after'
Get-Process | Where-Object Name -match 'Play Skyrim' | Stop-Process -Force

'--- again over it, with the server running'
$srv = Start-Process "$game\SkyrimSE.exe" -PassThru; Start-Sleep 1
$p = Start-Process "$root\out\SkyrimTogether-Installer.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES' -PassThru -Wait; Check "refuses while Skyrim is open (exit $($p.ExitCode))" ($p.ExitCode -ne 0)
$srv.Kill(); Start-Sleep 1
$p = Start-Process "$root\out\SkyrimTogether-Installer.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES' -PassThru -Wait; Check "installs over itself (exit $($p.ExitCode))" ($p.ExitCode -eq 0)

'--- off again'
$p = Start-Process "$mod\install\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES' -PassThru -Wait; Start-Sleep 4
$left = @(Get-ChildItem -Recurse -File $game | ForEach-Object { $_.FullName.Substring($game.Length + 1) }); "  left: $($left -join ', ')"
Check 'only Skyrim, the Address Library and server settings stay' ($left.Count -le 4)
Check 'icon is gone' (-not (Test-Path "$desk\Skyrim Together.lnk") -and -not (Test-Path "$common\Skyrim Together.lnk"))

'--- what Windows shows about a file from the internet'
try {
    New-Item -Force 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\System' | Out-Null
    Set-ItemProperty 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\System' EnableSmartScreen 1 -Type DWord; Set-ItemProperty 'HKLM:\SOFTWARE\Policies\Microsoft\Windows\System' ShellSmartScreenLevel 'Warn'
    Set-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer' SmartScreenEnabled 'Warn'
    Copy-Item "$root\out\SkyrimTogether-Installer.exe" "$desk\SkyrimTogether-Installer.exe"
    Set-Content -LiteralPath "$desk\SkyrimTogether-Installer.exe" -Stream Zone.Identifier -Value "[ZoneTransfer]`r`nZoneId=3`r`nHostUrl=https://github.com/Makwaio/skyrim-shared-world/releases/download/x/SkyrimTogether-Installer.exe"
    Start-Process explorer.exe "`"$desk\SkyrimTogether-Installer.exe`""; Start-Sleep 12; Shot 'a-warning'
    Get-Process | Where-Object { $_.MainWindowTitle -or $_.Name -match 'smartscreen' } | ForEach-Object { "  $($_.Name): $($_.MainWindowTitle)" }
    [Win]::ClickAt(298, 228); Start-Sleep 2; Shot 'b-more-info'
} catch { "  $_" }
"problems: $script:bad"; exit $script:bad
