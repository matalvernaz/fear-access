; standin_gog_setup.iss is a made-up setup that stands in for GOG's setup of the game in the tests (tools\test_installer.py builds it and runs it through a test setup of F.E.A.R. Access). GOG's own setup is never run by any test: it would install 16 GB and write the game's entries into Windows.
;
; It is shaped like GOG's where the wizard can tell: its name starts with setup_f.e.a.r, its data is in files beside it that end in -1.bin, -2.bin and -3.bin, it is an Inno Setup, it takes the folder from /DIR, and it leaves an uninstaller (unins000.exe with unins000.dat) in the folder it installs into. What it installs is a few small files with the names the wizard looks for, and three files of filler. It writes nothing into Windows' list of apps or the registry, and a real setup of F.E.A.R. Access refuses it: only a test setup takes its product name for GOG's.
;
; How it behaves comes from standin.ini beside it, section [standin], so one build serves every test:
;   delay=<milliseconds>   waits that long after each filler file, so there is progress to watch
;   linger=<milliseconds>  waits that long after its files are in, as GOG's setup does for DirectX
;   fail=1                 refuses before installing anything (its exit code is then 7)
;   fail=2                 installs everything, then ends with exit code 4
;   nogame=1               leaves FEAR.exe out
;   short=1                leaves the last filler file out
;   window=1               shows a message box that no switch hides (only for tests on a desktop nobody sees)
; Each run adds its command line to standin_ran.txt beside it, so a test can prove it was run, how, or not at all.

#ifndef Stage
  #error Compile this through tools\test_installer.py, which gives the folder of files to pack.
#endif
#ifndef OutputFolder
  #error Compile this through tools\test_installer.py, which gives the folder to build into.
#endif

[Setup]
AppId={{5B1F0E0C-6D0B-4C55-9B7E-2B8E7D1C9F10}
AppName=F.E.A.R. Access stand-in for GOG's setup
AppVersion=1.0
VersionInfoVersion=1.0.0.0
VersionInfoProductName=F.E.A.R. Access stand-in for GOG's setup
VersionInfoCompany=Nobody
DefaultDirName={autopf}\FEAR Access stand-in
DisableDirPage=auto
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
Uninstallable=yes
CreateUninstallRegKey=no
UninstallFilesDir={app}
DiskSpanning=yes
DiskSliceSize=10485760
SlicesPerDisk=1
Compression=none
OutputDir={#OutputFolder}
OutputBaseFilename=setup_f.e.a.r._platinum_collection_standin

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "{#Stage}\FEAR.exe"; DestDir: "{app}"; Check: WithGame; Flags: ignoreversion
Source: "{#Stage}\Default.archcfg"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\dxwrapper.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\dxwrapper.ini"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\filler1.bin"; DestDir: "{app}"; AfterInstall: Pause; Flags: ignoreversion
Source: "{#Stage}\filler2.bin"; DestDir: "{app}"; AfterInstall: Pause; Flags: ignoreversion
Source: "{#Stage}\filler3.bin"; DestDir: "{app}"; Check: NotShort; AfterInstall: Pause; Flags: ignoreversion

[Code]
procedure ExitProcess(Code: Cardinal); external 'ExitProcess@kernel32.dll stdcall';

function Setting(const Name: String): Integer;
begin
  Result := GetIniInt('standin', Name, 0, 0, 0, ExpandConstant('{src}\standin.ini'));
end;

function InitializeSetup(): Boolean;
begin
  SaveStringToFile(ExpandConstant('{src}\standin_ran.txt'), GetCmdTail + #13#10, True);
  if Setting('window') = 1 then
    MsgBox('A question from the stand-in that nobody was meant to see.', mbConfirmation, MB_YESNO);
  Result := True;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if Setting('fail') = 1 then
    Result := 'The stand-in was told to refuse.';
end;

function WithGame(): Boolean;
begin
  Result := Setting('nogame') = 0;
end;

function NotShort(): Boolean;
begin
  Result := Setting('short') = 0;
end;

procedure Pause();
begin
  Sleep(Setting('delay'));
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep <> ssPostInstall then
    exit;
  Sleep(Setting('linger'));
  if Setting('fail') = 2 then
    ExitProcess(4);
end;
