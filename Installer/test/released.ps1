# Downloads a released installer like a player does, lets Windows Defender look at it and at everything it installs, and checks that
# the icon on the desktop starts the game with the server from the front page. Without a tag: the latest release.
param([string]$Tag)
. Installer\test\helpers.ps1
New-Item -ItemType Directory -Force rel | Out-Null

'--- stand-ins'
StandIns
$steam = 'C:\Program Files (x86)\Steam'; $game = "$steam\steamapps\common\Skyrim Special Edition"; $mod = "$game\Data\SkyrimTogetherReborn"
New-Item -ItemType Directory -Force "$game\Data" | Out-Null
Copy-Item tmp\steam.exe $steam; Copy-Item tmp\SkyrimSE.exe $game
SteamKeys
(New-Object -ComObject Shell.Application).MinimizeAll()
$docs = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Skyrim Special Edition'
New-Item -ItemType Directory -Force $docs | Out-Null; 'x' | Set-Content "$docs\SkyrimPrefs.ini"

'--- the download'
$setup = "$root\rel\SkyrimTogether-Installer.exe"; $from = if ($Tag) { "releases/download/$Tag" } else { 'releases/latest/download' }
curl.exe -sSL --fail --retry 3 -o $setup "https://github.com/$env:GITHUB_REPOSITORY/$from/SkyrimTogether-Installer.exe"
"  $((Get-Item $setup).VersionInfo.ProductVersion.Trim()), $((Get-Item $setup).Length) bytes, sha256 $((Get-FileHash $setup).Hash.ToLower())"
if ($Tag) { Check 'it is the right version' ($Tag -like "v$((Get-Item $setup).VersionInfo.ProductVersion.Trim())*") }

'--- Defender'
try { Update-MpSignature; '  signatures updated' } catch { "  update: $_" }
"  signatures $((Get-MpComputerStatus).AntivirusSignatureLastUpdated)"
$mp = Get-ChildItem 'C:\ProgramData\Microsoft\Windows Defender\Platform\*\MpCmdRun.exe', 'C:\Program Files\Windows Defender\MpCmdRun.exe' -ErrorAction SilentlyContinue | Select-Object -First 1
function Scan($what) { $o = & $mp.FullName -Scan -ScanType 3 -File $what -DisableRemediation 2>&1 | Out-String; "  $($o.Trim() -replace "`r?`n", ' | ')"; Check "Defender finds nothing in $(Split-Path $what -Leaf)" ($LASTEXITCODE -eq 0) }
Scan $setup

'--- installing'
$p = Start-Process $setup -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -PassThru; $null = $p.WaitForExit(180000)
Check 'finds Skyrim and installs without an error' ($p.ExitCode -eq 0)
foreach ($f in 'SkyrimTogether.exe', 'STServer.dll', 'EarlyLoad.dll', 'TPProcess.exe', 'Play Skyrim Together.exe', 'install\server.txt', 'install\password.txt') { Check "$f is there" (Test-Path "$mod\$f") }
Check 'the Address Library is there' (Test-Path "$game\Data\SKSE\Plugins\versionlib-1-7-104-0.bin")
$icon = @('Desktop', 'CommonDesktopDirectory' | ForEach-Object { "$([Environment]::GetFolderPath($_))\Skyrim Together.lnk" } | Where-Object { Test-Path $_ })
Check 'the icon is on the desktop' ($icon.Count -eq 1)
Scan "$game\Data"

'--- the icon, straight into the server'
$address = "$(Get-Content "$mod\install\server.txt" -Raw)".Trim(); $password = "$(Get-Content "$mod\install\password.txt" -Raw)".Trim()
Check 'the installer knows an address and a password' ($address -match '^[\w.-]+:\d+$' -and $password.Length -ge 4)
Copy-Item -Force tmp\fakegame.exe "$mod\SkyrimTogether.exe"
Start-Process explorer.exe "`"$($icon[0])`""
Check 'asks who you are' (WaitText 'Who are you' 40)
Keys 'Bob{TAB}pass1{ENTER}'; Check 'starts the game' (WaitText 'Skyrim is starting' 15); Start-Sleep 3
$e = @(Get-Content "$mod\env.txt" -ErrorAction SilentlyContinue)
Check 'the game goes to the server from the installer' ($e -ccontains "STR_AUTOCONNECT=$address")
Check 'with the password of the server' ($e -ccontains "STR_PASSWORD=$password")
Check 'loads by itself and logs in by itself' ($e -ccontains 'STR_AUTOLOAD=STR_Start' -and $e -ccontains 'STR_AUTOLOGIN=Bob pass1')
# On the other branches the front page isn't filled in yet, publishing does that
if ($env:GITHUB_REF_NAME -eq 'main') { $page = Get-Content README.md -Raw; Check 'the front page names the same address and password' ($page.Contains($address) -and $page.Contains($password)) }
"problems: $script:bad"; exit $script:bad
