# Downloads the installer of the last release like a player does, lets Windows Defender look at it, installs it next to a stand-in
# for Skyrim and lets Defender look at everything it installed. Runs on a clean Windows on GitHub, not on a PC with Skyrim.
$ErrorActionPreference = 'Stop'
$root = (Get-Location).Path; $s_bad = 0
function Check($what, $ok) { "  $(if ($ok) { 'ok' } else { 'PROBLEM' }): $what"; if (-not $ok) { $script:s_bad++ } }
New-Item -ItemType Directory -Force rel | Out-Null
$game = "$root\rel\Skyrim Special Edition"; New-Item -ItemType Directory -Force "$game\Data" | Out-Null

@'
1 VERSIONINFO
FILEVERSION 1,7,104,0
PRODUCTVERSION 1,7,104,0
BEGIN
  BLOCK "StringFileInfo"
  BEGIN
    BLOCK "040904b0"
    BEGIN
      VALUE "FileVersion", "1.7.104.0"
      VALUE "ProductVersion", "1.7.104.0"
    END
  END
  BLOCK "VarFileInfo"
  BEGIN
    VALUE "Translation", 0x409, 1200
  END
END
'@ | Set-Content rel\v.rc
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath
"@echo off`r`ncall `"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul`r`ncd /d $root\rel`r`nrc /nologo v.rc`r`ncl /nologo /EHsc /MT ..\Installer\test\fakesteam.cpp v.res /FeSkyrimSE.exe advapi32.lib user32.lib`r`n" | Set-Content rel\b.bat
cmd /c rel\b.bat; Copy-Item rel\SkyrimSE.exe $game

'--- the download'
$setup = "$root\rel\SkyrimTogether-Installer.exe"
curl.exe -sSL --fail --retry 3 -o $setup "https://github.com/$env:GITHUB_REPOSITORY/releases/latest/download/SkyrimTogether-Installer.exe"
"  $((Get-Item $setup).VersionInfo.ProductVersion.Trim()), $((Get-Item $setup).Length) bytes, sha256 $((Get-FileHash $setup).Hash.ToLower())"

'--- Defender'
try { Update-MpSignature; '  signatures updated' } catch { "  update: $_" }
"  signatures $((Get-MpComputerStatus).AntivirusSignatureLastUpdated)"
$mp = Get-ChildItem 'C:\ProgramData\Microsoft\Windows Defender\Platform\*\MpCmdRun.exe', 'C:\Program Files\Windows Defender\MpCmdRun.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
function Scan($what) { $o = & $mp.FullName -Scan -ScanType 3 -File $what -DisableRemediation 2>&1 | Out-String; "  $($o.Trim() -replace "`r?`n", ' | ')"; Check "Defender finds nothing in $(Split-Path $what -Leaf)" ($LASTEXITCODE -eq 0) }
Scan $setup

'--- installing'
$p = Start-Process $setup -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/SKYRIM=`"$game`"" -PassThru; $null = $p.WaitForExit(180000)
Check 'installs without an error' ($p.ExitCode -eq 0)
foreach ($f in 'SkyrimTogether.exe', 'STServer.dll', 'EarlyLoad.dll', 'TPProcess.exe', 'Play Skyrim Together.exe', 'install\server.txt', 'install\password.txt') { Check "$f is there" (Test-Path "$game\Data\SkyrimTogetherReborn\$f") }
Check 'the Address Library is there' (Test-Path "$game\Data\SKSE\Plugins\versionlib-1-7-104-0.bin")
Check 'the icon is on the desktop' (@(@('Desktop', 'CommonDesktopDirectory') | Where-Object { Test-Path "$([Environment]::GetFolderPath($_))\Skyrim Together.lnk" }).Count -eq 1)
Scan "$game\Data"
"problems: $s_bad"; exit $s_bad
