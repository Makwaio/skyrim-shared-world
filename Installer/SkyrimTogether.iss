; The installer for players: one file, double click, and the game starts. No clicks when Skyrim is found by itself.
; Made by make.py, which fills the Stage folder.
; No scripts and nothing downloaded: antivirus programs block that. Everything that belongs to one Windows user (the save,
; the settings, who they are) is done by the desktop icon, play\play.cpp.

#ifndef Stage
  #error Run make.py, it fills the Stage folder and calls the compiler
#endif
#define Name "Skyrim Together: Shared World"
#define Page "https://github.com/Makwaio/skyrim-shared-world"
#define Mod "Data\SkyrimTogetherReborn"
#define PlayExe "Play Skyrim Together.exe"

[Setup]
AppId={{6E0B6C1D-6E3B-4C8C-9A55-1E5B7F0C2D31}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name}
AppPublisher=Makwaio (unofficial, not by the Together Team)
AppPublisherURL={#Page}
AppSupportURL={#Page}#something-doesnt-work
AppUpdatesURL={#Page}/releases/latest
VersionInfoVersion={#FileVersion}
VersionInfoDescription={#Name} - installer
VersionInfoCopyright=GNU GPL 3
DefaultDirName={code:SkyrimFolder}
AppendDefaultDirName=no
UsePreviousAppDir=no
DirExistsWarning=no
EnableDirDoesntExistWarning=no
DisableWelcomePage=no
DisableDirPage=no
DisableProgramGroupPage=yes
DisableReadyPage=yes
DisableReadyMemo=yes
AlwaysShowDirOnReadyPage=no
; Steam lets everybody write in its folder, so Windows doesn't have to ask for permission. If it does: InitializeSetup.
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
CloseApplications=no
RestartApplications=no
SetupMutex=SkyrimTogetherSharedWorldSetup
UninstallFilesDir={app}\{#Mod}\install
UninstallDisplayName={#Name}
UninstallDisplayIcon={app}\{#Mod}\{#PlayExe}
OutputDir={#Out}
OutputBaseFilename=SkyrimTogether-Installer
SetupIconFile=play\play.ico
WizardImageFile=wizard.bmp
WizardSmallImageFile=wizard-small.bmp
WizardStyle=modern
#ifdef Fast
Compression=lzma2/fast
#else
Compression=lzma2/max
#endif
SolidCompression=yes
LZMAUseSeparateProcess=yes
LZMANumBlockThreads=2

[Messages]
SetupAppTitle=Skyrim Together
SetupWindowTitle=Skyrim Together
WelcomeLabel1=Skyrim Together
WelcomeLabel2=%n
WizardSelectDir=Where is Skyrim?
SelectDirDesc=We couldn't find Skyrim by ourselves.
SelectDirLabel3=Pick the folder "Skyrim Special Edition". In Steam: right click Skyrim, Manage, Browse local files. That folder is the one.
SelectDirBrowseLabel=Then click Install.
WizardInstalling=Installing
InstallingLabel=This takes about a minute, then Skyrim Together starts by itself. You don't have to click anything.
FinishedHeadingLabel=Done!
FinishedLabelNoIcons=There's a new icon on your desktop: Skyrim Together. From now on that's all you need.%n%nThe first time it asks for a name and a password. Make them up and remember them.
FinishedLabel=There's a new icon on your desktop: Skyrim Together. From now on that's all you need.%n%nThe first time it asks for a name and a password. Make them up and remember them.
ClickFinish=
ExitSetupMessage=Skyrim Together isn't installed yet. Stop anyway?
ErrorCopying=Something stopped this file from being copied. If you have an antivirus, look if it blocked it. Then click "Try again".%n%n
ErrorReplacingExistingFile=This file can't be replaced. Close Skyrim if it's open, then click "Try again":
SetupAppRunningError=The installer is already open. Look for it at the bottom of your screen.
OnlyOnTheseArchitectures=Skyrim Together only works on 64-bit Windows.
WinVersionTooLowError=Skyrim Together needs Windows 10 or 11.
ConfirmUninstall=Take Skyrim Together off this PC?%n%nSkyrim itself stays, and so do your own saves. Your character stays on the server.
UninstalledAll=Skyrim Together is gone. Skyrim itself is still here.
UninstalledMost=Skyrim Together is gone. Some files couldn't be removed, they do no harm.

[InstallDelete]
; What the first installer (a script) left, the icon used to go through it
Type: files; Name: "{app}\{#Mod}\Play Skyrim Together.bat"
Type: files; Name: "{app}\{#Mod}\install\Start.ps1"
Type: files; Name: "{app}\{#Mod}\install\Install.ps1"
Type: files; Name: "{userdesktop}\Skyrim Together.lnk"; Check: WantsIcon

[Files]
Source: "{#Stage}\*"; DestDir: "{app}\Data"; Excludes: "\SKSE\*,\SkyrimTogetherReborn\config\STServer.ini"; Flags: ignoreversion recursesubdirs createallsubdirs
; Other mods use the Address Library too: it stays when this goes
Source: "{#Stage}\SKSE\*"; DestDir: "{app}\Data\SKSE"; Flags: ignoreversion recursesubdirs createallsubdirs uninsneveruninstall
; The settings of somebody's own server
Source: "{#Stage}\SkyrimTogetherReborn\config\STServer.ini"; DestDir: "{app}\{#Mod}\config"; Flags: onlyifdoesntexist uninsneveruninstall

[Icons]
Name: "{code:Desktop}\Skyrim Together"; Filename: "{app}\{#Mod}\{#PlayExe}"; WorkingDir: "{app}\{#Mod}"; Comment: "Play Skyrim together, everybody in one world"; Check: WantsIcon
Name: "{userprograms}\Skyrim Together"; Filename: "{app}\{#Mod}\{#PlayExe}"; WorkingDir: "{app}\{#Mod}"; Check: WantsIcon

[UninstallDelete]
Type: filesandordirs; Name: "{app}\{#Mod}\install\mods-new"
Type: files; Name: "{app}\{#Mod}\install\*.*"
Type: filesandordirs; Name: "{app}\{#Mod}\logs"
Type: filesandordirs; Name: "{app}\{#Mod}\cache"
Type: files; Name: "{app}\{#Mod}\*.log"
Type: dirifempty; Name: "{app}\{#Mod}\install"
Type: dirifempty; Name: "{app}\{#Mod}"

[Code]
const
  ModFolder = '{#Mod}';
  NeededVersion = '{#GameVersion}';
  SharingViolation = 32;
  GenericWrite = $40000000;
  ShareAll = 7;
  OpenExisting = 3;
  NoHandle = $FFFFFFFF;

var
  Found: String;      // the Skyrim folder
  Searched: Boolean;
  Missing: String;    // what was gone right after installing
  Timer: LongWord;    // presses the button of "Ready to Install"

function CreateFile(Name: String; Access, Share, Security, Disposition, Flags, Template: LongWord): THandle;
  external 'CreateFileW@kernel32.dll stdcall';
function CloseHandle(Handle: THandle): Boolean;
  external 'CloseHandle@kernel32.dll stdcall';
function SetTimer(Window, Id, Milliseconds, Callback: LongWord): LongWord;
  external 'SetTimer@user32.dll stdcall';
function KillTimer(Window, Id: LongWord): Boolean;
  external 'KillTimer@user32.dll stdcall';

function IsSkyrim(const Folder: String): Boolean;
begin
  Result := (Folder <> '') and FileExists(AddBackslash(Folder) + 'SkyrimSE.exe') and DirExists(AddBackslash(Folder) + 'Data');
end;

// Every "path" in Steam's list of libraries
procedure AddLibraries(const Steam: String; Libraries: TStringList);
var
  Raw: AnsiString;
  Text, Line: String;
  At: Integer;
begin
  if Steam = '' then
    Exit;
  Libraries.Add(Steam);
  if not LoadStringFromFile(AddBackslash(Steam) + 'steamapps\libraryfolders.vdf', Raw) then
    Exit;
  Text := UTF8Decode(Raw);
  At := Pos('"path"', Text);
  while At > 0 do begin
    Delete(Text, 1, At + 5);
    At := Pos('"', Text);
    Delete(Text, 1, At);
    Line := Copy(Text, 1, Pos('"', Text) - 1);
    StringChangeEx(Line, '\\', '\', True);
    if Line <> '' then
      Libraries.Add(Line);
    At := Pos('"path"', Text);
  end;
end;

procedure Search;
var
  Libraries: TStringList;
  Folder: String;
  I: Integer;
begin
  if Searched then
    Exit;
  Searched := True;
  // Told where: by ourselves after asking for permission, or by a test
  Folder := RemoveBackslashUnlessRoot(ExpandConstant('{param:SKYRIM|}'));
  if IsSkyrim(Folder) then begin
    Found := Folder;
    Exit;
  end;
  Libraries := TStringList.Create;
  try
    if RegQueryStringValue(HKLM32, 'SOFTWARE\Valve\Steam', 'InstallPath', Folder) then
      AddLibraries(Folder, Libraries);
    if RegQueryStringValue(HKCU, 'Software\Valve\Steam', 'SteamPath', Folder) then begin
      StringChangeEx(Folder, '/', '\', True);
      AddLibraries(Folder, Libraries);
    end;
    for I := 0 to Libraries.Count - 1 do begin
      Folder := AddBackslash(Libraries[I]) + 'steamapps\common\Skyrim Special Edition';
      if IsSkyrim(Folder) then begin
        Found := Folder;
        Exit;
      end;
    end;
  finally
    Libraries.Free;
  end;
  // The folder has another name
  if RegQueryStringValue(HKLM64, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 489830', 'InstallLocation', Folder) and IsSkyrim(Folder) then
    Found := RemoveBackslashUnlessRoot(Folder)
  else if RegQueryStringValue(HKLM32, 'SOFTWARE\Bethesda Softworks\Skyrim Special Edition', 'installed path', Folder) and IsSkyrim(Folder) then
    Found := RemoveBackslashUnlessRoot(Folder);
end;

function SkyrimFolder(Param: String): String;
begin
  Search;
  Result := Found;
  if Result = '' then
    Result := ExpandConstant('{commonpf32}\Steam\steamapps\common\Skyrim Special Edition');
end;

function Desktop(Param: String): String;
begin
  if IsAdmin then
    Result := ExpandConstant('{commondesktop}')
  else
    Result := ExpandConstant('{userdesktop}');
end;

// /NOICON is for tests on a PC where the mod is really used
function WantsIcon: Boolean;
begin
  Result := Pos('/NOICON', Uppercase(GetCmdTail)) = 0;
end;

procedure Say(const Heading, Text: String);
begin
  SuppressibleTaskDialogMsgBox(Heading, Text, mbError, MB_OK, ['OK'], 0, IDOK);
end;

function IsRightVersion(const Folder: String): Boolean;
var
  Have, Need: Int64;
  Text: String;
begin
  Result := True;
  if not GetPackedVersion(AddBackslash(Folder) + 'SkyrimSE.exe', Have) or not StrToVersion(NeededVersion, Need) then
    Exit;
  if ComparePackedVersion(Have, Need) = 0 then
    Exit;
  Result := False;
  Text := VersionToStr(Have);
  if ComparePackedVersion(Have, Need) < 0 then
    Say('Skyrim needs an update first', 'Open Steam, click Library, right click Skyrim, Properties, Updates, and let it update. Then open this installer again.' + #13#10#13#10 + 'You have ' + Text + ', it has to be ' + NeededVersion + '.')
  else
    Say('This installer is too old for your Skyrim', 'Steam put a newer Skyrim on this PC. Download the newest installer. If this is the newest one, ask the person who runs your server.' + #13#10#13#10 + 'You have ' + Text + ', this is made for ' + NeededVersion + '.');
end;

// A program that's running can't be written to
function IsInUse(const Name: String): Boolean;
var
  Handle: THandle;
begin
  Result := False;
  if not FileExists(Name) then
    Exit;
  Handle := CreateFile(Name, GenericWrite, ShareAll, 0, OpenExisting, 0, 0);
  if Handle = NoHandle then
    Result := DLLGetLastError = SharingViolation
  else
    CloseHandle(Handle);
end;

function IsPlaying(const Folder: String): Boolean;
var
  Base: String;
begin
  Base := AddBackslash(Folder);
  Result := IsInUse(Base + 'SkyrimSE.exe') or IsInUse(Base + ModFolder + '\SkyrimTogether.exe') or IsInUse(Base + ModFolder + '\SkyrimTogetherServer.exe') or IsInUse(Base + ModFolder + '\{#PlayExe}');
end;

function CanWrite(const Folder: String): Boolean;
var
  Name: String;
begin
  Name := AddBackslash(Folder) + 'Data\SkyrimTogetherInstaller.tmp';
  Result := SaveStringToFile(Name, 'x', False);
  if Result then
    DeleteFile(Name);
end;

// True when this can go on by itself. Otherwise it opens again, with permission, or says what is wrong.
function HasPermission(const Folder: String): Boolean;
var
  Code: Integer;
begin
  Result := CanWrite(Folder);
  if Result then
    Exit;
  if IsAdmin then begin
    Say('Windows doesn''t let this write in the Skyrim folder', 'If you have an antivirus, look if it blocked this installer and allow it. Then open the installer again.' + #13#10#13#10 + Folder);
    Exit;
  end;
  SuppressibleTaskDialogMsgBox('Windows is going to ask for permission', 'Click Yes in the next window.', mbInformation, MB_OK, ['OK'], 0, IDOK);
  if not ShellExec('runas', ExpandConstant('{srcexe}'), '/SKYRIM="' + Folder + '"', '', SW_SHOWNORMAL, ewNoWait, Code) then
    Say('That needs a Yes', 'Without permission Skyrim Together can''t be installed. Open the installer again and click Yes.');
end;

function InitializeSetup: Boolean;
begin
  Search;
  Result := True;
  if Found <> '' then
    Result := IsRightVersion(Found) and HasPermission(Found);
end;

// With every page before it skipped, Inno still shows "Ready to Install" (DisableReadyPage or not). It can't be pressed
// while the window is being made, so a moment later.
procedure PressInstall(Window, Msg, Id, Time: LongWord);
begin
  if (WizardForm.CurPageID <> wpReady) or not WizardForm.NextButton.Visible then
    Exit;
  KillTimer(0, Timer);
  WizardForm.NextButton.OnClick(WizardForm.NextButton);
end;

procedure InitializeWizard;
begin
  if (Found <> '') and not WizardSilent then
    Timer := SetTimer(0, 0, 100, CreateCallback(@PressInstall));
  WizardForm.WelcomeLabel2.Caption := 'This puts Skyrim Together into your Skyrim. After that you play in one world with your friends.' + #13#10#13#10 + 'We couldn''t find Skyrim by ourselves. You need Skyrim Special Edition from Steam, installed on this PC. The old Skyrim doesn''t work.' + #13#10#13#10 + 'If you have it, click Next and show us where it is.';
end;

// Opening the file is the only click: pages show up only when there is something to say
function ShouldSkipPage(PageID: Integer): Boolean;
begin
  if PageID = wpFinished then
    Result := Missing = ''
  else
    Result := ((PageID = wpWelcome) or (PageID = wpSelectDir)) and (Found <> '');
end;

procedure CurPageChanged(PageID: Integer);
begin
  if PageID = wpSelectDir then
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall);
  if (PageID = wpFinished) and (Missing <> '') then begin
    WizardForm.FinishedHeadingLabel.Caption := 'Almost...';
    WizardForm.FinishedLabel.Caption := 'Something took a part of Skyrim Together away again: ' + Missing + #13#10#13#10 + 'That''s almost always the antivirus, because it doesn''t know this program. Open your antivirus, look for "Quarantine" or "History", and restore it there. Then open this installer again.';
  end;
end;

function NextButtonClick(PageID: Integer): Boolean;
var
  Folder: String;
begin
  Result := True;
  if (PageID = wpSelectDir) then begin
    Folder := RemoveBackslashUnlessRoot(WizardDirValue);
    if CompareText(ExtractFileName(Folder), 'Data') = 0 then
      Folder := ExtractFileDir(Folder);
    if not IsSkyrim(Folder) then begin
      Say('Skyrim isn''t in that folder', 'It has to be the folder with SkyrimSE.exe in it. In Steam: right click Skyrim, Manage, Browse local files.');
      Result := False;
      Exit;
    end;
    WizardForm.DirEdit.Text := Folder;
    Result := IsRightVersion(Folder);
    if not Result then
      Exit;
    if not CanWrite(Folder) then begin
      Result := HasPermission(Folder);
      if not IsAdmin then
        WizardForm.Close; // the one with permission goes on
      Exit;
    end;
  end;
end;

procedure CancelButtonClick(PageID: Integer; var Cancel, Confirm: Boolean);
begin
  Confirm := PageID = wpInstalling;
end;

// Here and not on a page: when Skyrim is found no page is shown before installing
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not IsSkyrim(WizardDirValue) then
    Result := 'Skyrim isn''t in ' + WizardDirValue
  else
    while IsPlaying(WizardDirValue) do
      if SuppressibleTaskDialogMsgBox('Skyrim is still open', 'Close Skyrim and Skyrim Together first, then click Try again.', mbError, MB_RETRYCANCEL, ['Try again'], 0, IDCANCEL) <> IDRETRY then begin
        Result := 'Skyrim is still open. Close it and open this installer again.';
        Exit;
      end;
end;

procedure Look(const Name: String);
begin
  if (Missing = '') and not FileExists(ExpandConstant('{app}\') + Name) then
    Missing := ExtractFileName(Name);
end;

function IsComplete: Boolean;
begin
  Result := Missing = '';
end;

procedure StartPlaying;
var
  Play: String;
  Code: Integer;
begin
  Play := ExpandConstant('{app}\') + ModFolder + '\{#PlayExe}';
  // Through Explorer when this has administrator rights, so that the game doesn't get them
  if IsAdmin then
    Exec(ExpandConstant('{win}\explorer.exe'), '"' + Play + '"', '', SW_SHOWNORMAL, ewNoWait, Code)
  else
    Exec(Play, '', ExtractFileDir(Play), SW_SHOWNORMAL, ewNoWait, Code);
end;

procedure CurStepChanged(Step: TSetupStep);
begin
  // Straight into the game, unless something is gone (then the last page says so)
  if (Step = ssDone) and not WizardSilent and IsComplete then
    StartPlaying;
  if Step <> ssPostInstall then
    Exit;
  WizardForm.StatusLabel.Caption := 'Checking if everything is there...';
  WizardForm.FilenameLabel.Caption := '';
  WizardForm.Refresh;
  Sleep(3000); // an antivirus needs a moment to take something away
  Look(ModFolder + '\SkyrimTogether.exe');
  Look(ModFolder + '\{#PlayExe}');
  Look(ModFolder + '\TPProcess.exe');
  Look(ModFolder + '\EarlyLoad.dll');
  Look(ModFolder + '\STServer.dll');
  Look(ModFolder + '\libcef.dll');
  Look(ModFolder + '\d3dcompiler_47.dll');
  Look('Data\SkyrimTogether.esp');
  Look('Data\SKSE\Plugins\versionlib-{#LibraryVersion}.bin');
end;

// ---- Taking it off again

// The files of other mods that a server sent, as listed by the game (ModPack.cpp): "file <tab> path in Data <tab> ..."
procedure RemoveServerMods(Plugins: TStringList);
var
  Lines: TArrayOfString;
  Data, Line, Kind, Path: String;
  I, At: Integer;
begin
  Data := ExpandConstant('{app}\Data\');
  if not LoadStringsFromFile(ExpandConstant('{app}\') + ModFolder + '\install\mods.txt', Lines) then
    Exit;
  for I := 0 to GetArrayLength(Lines) - 1 do begin
    Line := Trim(Lines[I]);
    At := Pos(#9, Line);
    if At = 0 then
      Continue;
    Kind := Copy(Line, 1, At - 1);
    Path := Copy(Line, At + 1, Length(Line));
    At := Pos(#9, Path);
    if At > 0 then
      Path := Copy(Path, 1, At - 1);
    StringChangeEx(Path, '/', '\', True);
    if (Path = '') or (Pos('..', Path) > 0) or (Pos(':', Path) > 0) or (Copy(Path, 1, 1) = '\') then
      Continue;
    if Kind = 'plugin' then
      Plugins.Add(Lowercase(Path))
    else if Kind = 'file' then begin
      DeleteFile(Data + Path);
      if FileExists(Data + Path + '.before-together') then
        RenameFile(Data + Path + '.before-together', Data + Path);
      Path := ExtractFileDir(Data + Path);
      while (Length(Path) > Length(Data)) and RemoveDir(Path) do
        Path := ExtractFileDir(Path);
    end;
  end;
end;

procedure SwitchOff(Plugins: TStringList);
var
  Raw: AnsiString;
  Old, New, Line, Name: String;
  At: Integer;
begin
  Name := ExpandConstant('{localappdata}\Skyrim Special Edition\Plugins.txt');
  if not LoadStringFromFile(Name, Raw) then
    Exit;
  Old := String(Raw);
  New := '';
  while Old <> '' do begin
    At := Pos(#10, Old);
    if At = 0 then
      At := Length(Old);
    Line := Copy(Old, 1, At);
    Delete(Old, 1, At);
    if Copy(Trim(Line), 1, 1) = '*' then
      At := Plugins.IndexOf(Lowercase(Copy(Trim(Line), 2, Length(Line))))
    else
      At := Plugins.IndexOf(Lowercase(Trim(Line)));
    if At < 0 then
      New := New + Line;
  end;
  if New <> String(Raw) then
    SaveStringToFile(Name, AnsiString(New), False);
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Plugins: TStringList;
  Saves: String;
begin
  if (Step <> usUninstall) or not WantsIcon then
    Exit;
  Plugins := TStringList.Create;
  try
    Plugins.Add('skyrimtogether.esp');
    Plugins.Add('skyrimtogetherquestpatches.esp');
    RemoveServerMods(Plugins);
    SwitchOff(Plugins);
  finally
    Plugins.Free;
  end;
  Saves := ExpandConstant('{userdocs}\My Games\Skyrim Special Edition\Saves\');
  DeleteFile(Saves + 'STR_Start.ess');
  DeleteFile(Saves + 'STR_Ticket.txt');
  DeleteFile(Saves + 'STR_World.ess');
  DeleteFile(Saves + 'STR_World.skse');
  RegDeleteKeyIncludingSubkeys(HKCU, 'Software\SkyrimTogetherSharedWorld');
end;
