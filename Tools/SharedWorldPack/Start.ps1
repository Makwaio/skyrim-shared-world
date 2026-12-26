# Starts Skyrim Together. The first time it asks for the join code of the server and who you are, after that nothing.
$here = $PSScriptRoot
$game = Split-Path -Parent $here
$serverFile = Join-Path $here 'server.txt'
$passwordFile = Join-Path $here 'password.txt'
function Read-Line($path) { if ([IO.File]::Exists($path)) { $t = [IO.File]::ReadAllText($path).Trim(); if ($t) { return ($t -split "`r?`n")[0].Trim() } }; return '' }
function Say($text, $color = 'Gray') { Write-Host "  $text" -ForegroundColor $color }

$server = Read-Line $serverFile
$password = Read-Line $passwordFile
while (-not $server) {
    Say ''
    Say 'First time? Paste the join code your friend gave you (right click pastes) and press Enter.' Cyan
    $code = (Read-Host '  Join code').Trim().Trim('"')
    if (-not $code) { break }
    if ($code -match '^[\w.-]+:\d{1,5}$') { $server = $code; $password = (Read-Host '  Password of the server (Enter if there is none)').Trim() }
    else {
        try {
            $text = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String(($code -replace '\s', '')))
            if ($text -notmatch '^STR\|([\w.-]+:\d{1,5})\|(.*)$') { throw 'no' }
            $server = $Matches[1]; $password = $Matches[2]
        } catch { Say "That isn't a complete join code. Copy all of it and try again." Yellow; continue }
    }
    [IO.File]::WriteAllText($serverFile, $server)
    [IO.File]::WriteAllText($passwordFile, $password)
}

$env:STR_AUTOCONNECT = $server
$env:STR_PASSWORD = $password
$env:STR_AUTOLOGIN = ''
$env:STR_AUTOLOAD = ''
if ($server) {
    $env:STR_AUTOLOAD = 'STR_Start'
    # The game keeps a code to stay logged in with. Without one: ask once, the server remembers it after that.
    $ticket = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Skyrim Special Edition\Saves\STR_Ticket.txt'
    if ((Read-Line $ticket) -ne $server) {
        Say ''
        Say 'Who are you? Played on this server before: the same name and password. New: make them up.' Cyan
        $name = (Read-Host '  Your name, one word').Trim() -replace '\s', ''
        if ($name) {
            $secret = Read-Host "  Your own password, one word (it doesn't show while you type)" -AsSecureString
            $plain = (New-Object Management.Automation.PSCredential 'x', $secret).GetNetworkCredential().Password -replace '\s', ''
            if ($plain) { $env:STR_AUTOLOGIN = "$name $plain" }
        }
    }
    Say ''
    Say 'Starting Skyrim. It gets you in the world by itself, that takes a minute or two.' Green
}
Start-Process -FilePath (Join-Path $game 'SkyrimTogether.exe') -WorkingDirectory $game
Start-Sleep -Seconds 4