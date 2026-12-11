; The Windows installer. tools\make_release.py compiles it from the same files
; as the zip: AppVersion, Source (that zip, unpacked), Icon and Output.
; It installs the launcher, not the game: setup builds that from the player's disc.

[Setup]
AppId=qpr2-pc-fan-port
AppName=Overpower Racing
AppVersion={#AppVersion}
AppPublisher=Overpower Racing contributors
; short, no spaces, and writable without administrator rights: the build goes here
DefaultDirName={sd}\Games\QPR2
DisableDirPage=no
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
LicenseFile={#Source}\LICENSE
InfoBeforeFile={#Source}\START-HERE.txt
OutputDir={#Output}
OutputBaseFilename=overpower-{#AppVersion}-setup
SetupIconFile={#Icon}
UninstallDisplayIcon={app}\qpr2.ico
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: desktopicon; Description: "Put a shortcut on the desktop"

[InstallDelete]
; the shortcuts of the versions before the program was renamed
Type: files; Name: "{autoprograms}\QPR2 Recomp.lnk"
Type: files; Name: "{autodesktop}\QPR2 Recomp.lnk"
Type: files; Name: "{autoprograms}\QPR2.lnk"
Type: files; Name: "{autodesktop}\QPR2.lnk"
; files a newer version no longer has must not be built into the game
Type: filesandordirs; Name: "{app}\src"; Check: NotADevelopmentCopy
Type: filesandordirs; Name: "{app}\patches"; Check: NotADevelopmentCopy
Type: filesandordirs; Name: "{app}\tools"; Check: NotADevelopmentCopy
#ifdef Prebuilt
Type: filesandordirs; Name: "{app}\python"; Check: NotADevelopmentCopy
#endif

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion
Source: "{#Icon}"; DestDir: "{app}"; DestName: "qpr2.ico"; Flags: ignoreversion

[Icons]
#ifdef Prebuilt
; the ready-built download brings its own Python, so no script window in between
Name: "{autoprograms}\Overpower Racing"; Filename: "{app}\python\pythonw.exe"; Parameters: "-E -s ""{app}\launcher.pyw"""; WorkingDir: "{app}"; IconFilename: "{app}\qpr2.ico"
Name: "{autodesktop}\Overpower Racing"; Filename: "{app}\python\pythonw.exe"; Parameters: "-E -s ""{app}\launcher.pyw"""; WorkingDir: "{app}"; IconFilename: "{app}\qpr2.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\python\pythonw.exe"; Parameters: "-E -s ""{app}\launcher.pyw"""; WorkingDir: "{app}"; Description: "Open QPR2"; Flags: postinstall nowait skipifsilent
#else
Name: "{autoprograms}\Overpower Racing"; Filename: "{app}\start.cmd"; WorkingDir: "{app}"; IconFilename: "{app}\qpr2.ico"; Flags: runminimized
Name: "{autodesktop}\Overpower Racing"; Filename: "{app}\start.cmd"; WorkingDir: "{app}"; IconFilename: "{app}\qpr2.ico"; Flags: runminimized; Tasks: desktopicon

[Run]
; without Python the launcher cannot open, so offer the tools first
Filename: "{app}\install-tools.cmd"; Description: "Install Python and the free build tools (needed once)"; Flags: postinstall shellexec waituntilterminated skipifsilent; Check: NoPython
Filename: "{app}\start.cmd"; Description: "Open QPR2"; Flags: postinstall shellexec nowait skipifsilent runminimized
#endif

[UninstallDelete]
Type: filesandordirs; Name: "{app}\logs"
Type: filesandordirs; Name: "{app}\tools\__pycache__"
Type: files; Name: "{app}\launcher.json"
Type: filesandordirs; Name: "{app}\__pycache__"
#ifdef Prebuilt
; Python leaves caches in its own folder
Type: filesandordirs; Name: "{app}\python"
#endif

[Code]
function NoPython: Boolean;
begin
  Result := not FileExists(ExpandConstant('{win}\pyw.exe')) and
            not FileExists(ExpandConstant('{localappdata}\Programs\Python\Launcher\pyw.exe'));
end;

function NotADevelopmentCopy: Boolean;
begin
  Result := not DirExists(ExpandConstant('{app}\.git'));
end;

{ The built game is large and can be made again; saves (recomp\hdd) cannot. }
procedure RemoveBuiltGame;
var
  Found: TFindRec;
  Folder, Path: String;
begin
  Folder := ExpandConstant('{app}\recomp');
  if FindFirst(Folder + '\*', Found) then
  try
    repeat
      if (Found.Name <> '.') and (Found.Name <> '..') and (CompareText(Found.Name, 'hdd') <> 0) then
      begin
        Path := Folder + '\' + Found.Name;
        if Found.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0 then
          DelTree(Path, True, True, True)
        else
          DeleteFile(Path);
      end;
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
  RemoveDir(Folder);
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
begin
  if (Step = usPostUninstall) and DirExists(ExpandConstant('{app}\recomp')) then
  begin
    if SuppressibleMsgBox('Also remove the built game and the files unpacked from your disc?' + #13#10 + #13#10 +
         'Your saved games and your own maps are kept either way.',
         mbConfirmation, MB_YESNO, IDNO) = IDYES then
      RemoveBuiltGame;
    RemoveDir(ExpandConstant('{app}'));
  end;
end;
