; fear_access.iss is the setup wizard for F.E.A.R. Access, for Inno Setup 6. It is compiled through tools\make_installer.py, which says which build to pack; nothing here reads the checkout's own build folder.
;
; It does to a game folder what tools\install.py does (tools\test_installer.py compares the two byte for byte): the plugin, the speech helper and Prism go into the game's scripts folder, the level name tables into scripts\fear_access_levels, the sound cues into scripts\fear_access_game\FEARAccess\Sounds; Default.archcfg, the game's list of archives, gets a line naming scripts\fear_access_game, so the game reads that folder as one of its own resource trees; and dxwrapper.ini gets LoadPlugins = 1, so the DxWrapper that GOG ships loads the plugin. A copy of each changed file is kept once, as .orig. A mod that is already there is replaced, and the wizard says which build it found and what will happen to it.
;
; The folder it installs into is the game's own, so its uninstaller lives in scripts\fear_access_uninstall: GOG's setup is Inno Setup too and keeps its own unins000 files in the game folder. Uninstalling always takes the line out of Default.archcfg again (a line naming a folder that's gone is the one state that might stop the game starting) and puts the file back byte for byte when nothing else changed in it. It leaves dxwrapper.ini as it is (other plugins may need it), and the player's settings, tips and logs.
;
;
; Before anything else, setup asks GitHub for the project's newest release, and if that build is newer than the one it carries, it fetches the newest setup and hands over to it. So any copy of this file, however old, puts the newest build into the game. What it fetches must be signed with the project's own key; when GitHub can't be asked, or anything about the answer is wrong, setup goes on with the build it carries and says why. "The newest build" below is the whole of it, and docs\setup.md the account.
;
; When no game is found, the wizard looks for GOG's own setup of the game near itself (its own folder and the folders in it, the folder above and the folders in that, then Downloads) and offers to run it. GOG's wizard can't be used with a screen reader, so it is run with no window at all, and this wizard shows how far it is. The running, measuring and stopping is done by a small program the setup carries, src\setup_helper\setup_helper.c. What GOG's setup does when run this way was learned by reading its script, never by running it: docs\setup.md has what was found and what is still unproven.

#ifndef Payload
  #error Compile this through tools\make_installer.py, which gives the folder of the build to pack.
#endif
#ifndef ModVersion
  #error Compile this through tools\make_installer.py, which gives the version.
#endif
#ifndef Readme
  #error Compile this through tools\make_installer.py, which gives the text for the information page.
#endif
#ifndef Licences
  #error Compile this through tools\make_installer.py, which gives the text with the licences of what the mod uses.
#endif
#ifndef OutputName
  #error Compile this through tools\make_installer.py, which gives the setup's file name.
#endif
#ifndef AsiSha256
  #error Compile this through tools\make_installer.py, which gives the SHA-256 of the plugin it packs.
#endif
#ifndef BuildCommit
  #error Compile this through tools\make_installer.py, which gives the commit the build was made from.
#endif
#ifndef BuildDate
  #error Compile this through tools\make_installer.py, which gives the date of that commit.
#endif
#ifndef BuildNumber
  #error Compile this through tools\make_installer.py, which gives the build number (how many commits the source had).
#endif
#ifndef UpdateKey
  #error Compile this through tools\make_installer.py, which gives the public key that newer builds must be signed with.
#endif

; A test setup has an identity of its own, so trying it out never touches the entry of a real install in Windows' list of apps. It asks nothing of GitHub: only when /TESTURL=<address> is given does it look for a newer build, there, and it takes one signed with the tests' key. It differs from the real one in three more ways, all so that the tests can stand in for GOG's setup without ever running it: it takes the tests' made-up setup for GOG's (the real setup refuses it, and a test checks that), /TESTFREE=<bytes> tells it how much room to pretend every drive has, and /TESTPACE=<milliseconds> makes it wait that long after each megabyte of GOG's files it checks (the made-up setup's files are small, and a test has to have time to watch that step and to stop it).
#ifdef TestSetup
  #define AppGuid "7C0E9242-5A30-4DEF-BDAD-8F9E4430C97F"
  #define AppName "F.E.A.R. Access (setup test)"
#else
  #define AppGuid "A9C49053-DF71-4F60-AD44-FF7BF3D2F740"
  #define AppName "F.E.A.R. Access"
#endif

[Setup]
AppId={{{#AppGuid}}
AppName={#AppName}
AppVersion={#ModVersion}
AppVerName={#AppName} {#ModVersion}
VersionInfoVersion={#ModVersion}.0
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} Setup
DefaultDirName={code:DefaultGameFolder}
AppendDefaultDirName=no
DirExistsWarning=no
EnableDirDoesntExistWarning=no
UsePreviousAppDir=yes
DisableDirPage=no
DisableWelcomePage=no
DisableProgramGroupPage=yes
AlwaysShowDirOnReadyPage=yes
PrivilegesRequired=admin
CloseApplications=no
RestartApplications=no
UninstallFilesDir={app}\scripts\fear_access_uninstall
UninstallDisplayName={#AppName} {#ModVersion}
AppReadmeFile={app}\scripts\fear_access_readme.txt
InfoBeforeFile={#Readme}
SetupLogging=yes
UninstallLogging=yes
Compression=lzma2/max
SolidCompression=yes
ShowLanguageDialog=no
WizardStyle=modern
#ifdef OutputFolder
OutputDir={#OutputFolder}
#endif
OutputBaseFilename={#OutputName}

[ISSigKeys]
; The public half of the key that newer builds are signed with. The private half is never in the repository.
Name: updatekey; KeyFile: "{#UpdateKey}"; RuntimeID: updatekey

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Messages]
; The wizard's own wording, with "choose" for "click": nobody using this setup with a screen reader clicks anything.
WelcomeLabel2=This puts [name/ver] into your copy of F.E.A.R.%n%nClose the game before you go on.
ClickNext=Choose Next to go on, or Cancel to leave Setup.
InfoBeforeLabel=What this setup needs, what it does, and how to take the mod out again.
InfoBeforeClickLabel=When you are ready to go on, choose Next.
WizardSelectDir=The game's folder
SelectDirDesc=Where is F.E.A.R. installed?
SelectDirLabel3=[name] goes into the folder F.E.A.R. is installed in. Setup found the game in the folder below.
SelectDirBrowseLabel=To go on, choose Next. To give another folder, type it here or choose Browse.
ReadyLabel1=Setup is ready to put [name] into your copy of F.E.A.R.
ReadyLabel2a=Choose Install to go on, or Back to change something.
ReadyLabel2b=Choose Install to go on.
FinishedLabelNoIcons=[name] is in your copy of F.E.A.R. Start the game as you always do. While you play, F1 opens the mod's help.
FinishedLabel=[name] is in your copy of F.E.A.R. Start the game as you always do. While you play, F1 opens the mod's help.
ClickFinish=Choose Finish to close Setup.
CannotContinue=Setup can't go on. Choose Cancel to leave, or Back to try again.

[Files]
; Setup's own helper comes first, so it can be taken out at the start without unpacking everything before it. It is never copied into the game.
Source: "{#Payload}\fear_access_wizard_helper.exe"; Flags: dontcopy
Source: "{#Payload}\fear_access.asi"; DestDir: "{app}\scripts"; Flags: ignoreversion
Source: "{#Payload}\fear_access_speech.exe"; DestDir: "{app}\scripts"; Flags: ignoreversion
Source: "{#Payload}\prism.dll"; DestDir: "{app}\scripts"; Flags: ignoreversion
; Cues and tables by pattern, as tools\install.py takes them, so a build with more of either needs no change here.
Source: "{#Payload}\game\FEARAccess\Sounds\*.wav"; DestDir: "{app}\scripts\fear_access_game\FEARAccess\Sounds"; Flags: ignoreversion
Source: "{#Payload}\fear_access_levels\*.txt"; DestDir: "{app}\scripts\fear_access_levels"; Flags: ignoreversion
Source: "{#Readme}"; DestDir: "{app}\scripts"; DestName: "fear_access_readme.txt"; Flags: ignoreversion
Source: "{#Licences}"; DestDir: "{app}\scripts"; DestName: "fear_access_licences.txt"; Flags: ignoreversion

[InstallDelete]
; The builds' symbols, which older setups put here. Nothing in the game reads them.
Type: files; Name: "{app}\scripts\fear_access.pdb"
Type: files; Name: "{app}\scripts\fear_access_speech.pdb"

[UninstallDelete]
; The mod's own folders go whole: an install made by tools\install.py, or by a newer setup, may have left files in them this setup never listed.
Type: filesandordirs; Name: "{app}\scripts\fear_access_game"
Type: filesandordirs; Name: "{app}\scripts\fear_access_levels"
Type: filesandordirs; Name: "{app}\scripts\fear_access_previous"
Type: dirifempty; Name: "{app}\scripts"

[Run]
Filename: "{app}\FEAR.exe"; WorkingDir: "{app}"; Description: "Start F.E.A.R. now"; Flags: postinstall nowait skipifsilent unchecked runasoriginaluser

[Code]
const
  // The folder the game reads as a resource tree, as Default.archcfg names it (relative to the game's folder). tools\install.py has the same name.
  TreeLine = 'scripts\fear_access_game';
  // Where GOG's setup of F.E.A.R. Platinum Collection records the game's folder, and where it puts the game unless told otherwise.
  GogKey = 'SOFTWARE\GOG.com\Games\1423058413';
  UsualFolder = 'C:\GOG Games\F.E.A.R. Platinum Collection';

  // GOG's own setup of the game in the one build this setup was written against, 2.1.0.7 (80111): the SHA-256 of its .exe. What else is known of that build is in KnownBuild below.
  KnownSetupSha256 = 'ccba686c3f1a78e21e9fe1d94210ee46682e5537166b5c106e3b6a12c4e312f2';
  KnownSetupName = 'build 2.1.0.7 (80111), the one this setup was made with';
  // The name under which GOG's setup marks itself as running. A second copy of it shows a message box that no switch hides, so this setup looks first.
  GogSetupMutex = 'F.E.A.R. Platinum';
  // The product name of the tests' made-up setup (installer\test\standin_gog_setup.iss). Only a test setup takes it for GOG's.
  StandInProduct = 'F.E.A.R. Access stand-in for GOG''s setup';
  // A file this setup puts into the game's new folder before GOG's setup starts, and takes out when the game is whole. While it is there, what is in the folder is an install that didn't finish, and all of it came from that install, because the folder was empty or not there when the file was written.
  UnfinishedMark = 'fear_access_game_install_unfinished.txt';
  LineBreaks = #13#10#13#10;

  // Where the newest build is: GitHub sends each name after this address on to the file of that name in the project's newest release. The first file says which build it is and has the SHA-256 of the second; beside it, with .issig added to its name, lies its signature.
  NewestAt = 'https://github.com/matalvernaz/fear-access/releases/latest/download/';
  NewestFile = 'fear_access_latest.txt';
  NewestSetup = 'fear_access_setup.exe';
  // How long GitHub gets to answer, for both small files together. Usually it takes well under a second.
  AskSeconds = 8;
  // A fetched setup is started from a folder of this name inside the first setup's own temporary folder, and leaves its word for the first one there: that its window is up, and that the player wants the game started.
  FetchedFolder = 'fear_access_fetched';
  UpMark = 'wizard_is_up.txt';
  StartMark = 'start_the_game.txt';

  // What Follow is watching the helper do.
  ReadingFiles = 1;
  InstallingFiles = 2;
  RemovingFiles = 3;

type
  // A file that may be GOG's setup of the game, as the helper and this script found it.
  TGogSetup = record
    Path: String;
    // Why it can't be used, in words for the player; empty if it can.
    Fault: String;
    // Which setup it is, for the wizard's texts.
    Name: String;
    Signer: String;
    // Known: everything about this build is on record (Expect has it as "key=value" lines), so its data files can be checked byte for byte and a finished install by its size.
    Known: Boolean;
    Expect: TArrayOfString;
    // The tests' made-up setup. Never set in a real setup.
    StandIn: Boolean;
    Parts: Integer;
    // The bytes of its data files, of the game once installed, of the largest lot of packed pieces it keeps in the temporary folder, and of the files a cloud folder still has to bring onto this computer.
    DataBytes: Int64;
    GameBytes: Int64;
    PieceBytes: Int64;
    FetchBytes: Int64;
    // The data files, and those of all its files that are still in the cloud, each in quotes, as arguments for the helper.
    PartFiles: String;
    FetchFiles: String;
  end;

  // The newest build, as the project's signed description of it says.
  TNewest = record
    Version, Commit, Date, Sha256: String;
    Number: Integer;
    Size: Int64;
  end;

var
  // What came of asking GitHub, in a sentence for the player: the Welcome page says it, and /CHECK writes it down. FetchWanted: there is a newer build, and it is to be fetched once the wizard's window can show how far that is.
  UpdateWords: String;
  Newest: TNewest;
  FetchWanted: Boolean;
  UpTimer: Cardinal;
  UpSeen: Boolean;
  // The player chose (or /INSTALLGAME asked) to have the game installed first.
  InstallingGame: Boolean;
  // The page that offers that is only shown when the folder the wizard starts with holds no game.
  OfferNeeded: Boolean;
  Gog: TGogSetup;
  OfferPage: TWizardPage;
  OfferIntro: TNewStaticText;
  OfferInstall, OfferHave: TNewRadioButton;
  OfferFile: TNewEdit;
  WorkPage: TOutputProgressWizardPage;
  WorkNote: TNewStaticText;
  StopButton: TNewButton;
  StopQuestion: String;
  // StopAsked: the helper is to be told to stop. StopAllowed: a stop is harmless at this moment. StopLate: the stop came when the game's files were all copied, so the game is kept. StopBusy: the Stop button's own question is open.
  StopAsked, StopAllowed, StopLate, StopBusy: Boolean;
  FollowKind: Integer;
  FollowTotal, FollowMargin: Int64;
  // While the helper runs something: its status file, and the file that tells it to stop, so that a setup that ends early can still say so.
  HelperStatus, HelperStop: String;
  HelperRunning: Boolean;
  GameInstalledNow: Boolean;
  GogLog, ReadyTight, LateNote: String;
  PlainCaption, PlainDiskSpace: String;
  // What the progress page's two lines say right now.
  ShownFirst, ShownSecond: String;

function ProcessId(): Cardinal; external 'GetCurrentProcessId@kernel32.dll stdcall';
function TickCount(): Cardinal; external 'GetTickCount@kernel32.dll stdcall';
function MsgWaitForMultipleObjects(Count, Handles: Cardinal; WaitAll: BOOL; Milliseconds, WakeMask: Cardinal): Cardinal; external 'MsgWaitForMultipleObjects@user32.dll stdcall';
function SetTimer(Window, Id, Milliseconds, Callback: Cardinal): Cardinal; external 'SetTimer@user32.dll stdcall';
function KillTimer(Window, Id: Cardinal): BOOL; external 'KillTimer@user32.dll stdcall';
function AllowSetForegroundWindow(Process: Cardinal): BOOL; external 'AllowSetForegroundWindow@user32.dll stdcall';
procedure ExitProcess(Code: Cardinal); external 'ExitProcess@kernel32.dll stdcall';

// Puts the progress page's two lines up. Setting them also lets the window answer what is waiting for it.
procedure ShowWork(const First, Second: String);
begin
  ShownFirst := First;
  ShownSecond := Second;
  WorkPage.SetText(First, Second);
end;

// Waits about that long while the progress page is up, and answers at once whatever other programs ask of the window meanwhile. A screen reader reads a window by asking it, one question for each thing it wants to know. With a plain Sleep every answer waited for the sleep's end, and reading the page took a quarter of a minute (the wizard walk of Dec 29 showed it).
procedure WaitAwake(Milliseconds: Integer);
var
  Start, Now: Int64;
begin
  Start := TickCount();
  repeat
    Now := TickCount();
    if (Now < Start) or (Now - Start >= Milliseconds) then
      break;

    // Returns when the time is up or when anything arrives for the window, whichever is first (1279 is QS_ALLINPUT).
    MsgWaitForMultipleObjects(0, 0, False, Milliseconds - (Now - Start), 1279);
    WorkPage.SetText(ShownFirst, ShownSecond);
  until False;
end;

// The two files this setup edits are handled as bytes, never as text: whatever line endings and odd characters they hold come through untouched. So the helpers below only read single bytes and copy runs of them.
function ByteAt(const Data: AnsiString; Index: Integer): Integer;
begin
  Result := Ord(Data[Index]);
end;

function Bytes(const Text: String): AnsiString;
begin
  Result := AnsiString(Text);
end;

function IsBlankByte(Value: Integer): Boolean;
begin
  Result := (Value = 32) or (Value = 9) or (Value = 13) or (Value = 11) or (Value = 12);
end;

function LowerByte(Value: Integer): Integer;
begin
  if (Value >= 65) and (Value <= 90) then
    Result := Value + 32
  else
    Result := Value;
end;

// The line that starts at byte Start: Last is its last byte before the line break (Start - 1 for an empty line), and Next is where the line after it starts (past the end of Data after the last line). A line ends at a line feed, a carriage return, or the two together.
procedure LineAt(const Data: AnsiString; Start: Integer; var Last, Next: Integer);
var
  Index, Size: Integer;
  Found: Boolean;
begin
  Size := Length(Data);
  Index := Start;
  Found := False;
  while (Index <= Size) and not Found do
  begin
    if (ByteAt(Data, Index) = 10) or (ByteAt(Data, Index) = 13) then
      Found := True
    else
      Index := Index + 1;
  end;
  Last := Index - 1;
  Next := Index + 1;
  if Found then
    if ByteAt(Data, Index) = 13 then
      if Index < Size then
        if ByteAt(Data, Index + 1) = 10 then
          Next := Index + 2;
end;

// Whether bytes First to Last of Data, without the blanks at either end, spell Text, whatever the case of its letters.
function SpanIs(const Data: AnsiString; First, Last: Integer; const Text: String): Boolean;
var
  Index: Integer;
  Trimming: Boolean;
begin
  Trimming := True;
  while Trimming and (First <= Last) do
  begin
    if IsBlankByte(ByteAt(Data, First)) then
      First := First + 1
    else
      Trimming := False;
  end;
  Trimming := True;
  while Trimming and (Last >= First) do
  begin
    if IsBlankByte(ByteAt(Data, Last)) then
      Last := Last - 1
    else
      Trimming := False;
  end;
  Result := (Last - First + 1) = Length(Text);
  if Result then
    for Index := 1 to Length(Text) do
      if LowerByte(ByteAt(Data, First + Index - 1)) <> LowerByte(Ord(Text[Index])) then
        Result := False;
end;

function HasTreeLine(const Data: AnsiString): Boolean;
var
  Start, Last, Next: Integer;
begin
  Result := False;
  Start := 1;
  while (Start <= Length(Data)) and not Result do
  begin
    LineAt(Data, Start, Last, Next);
    if SpanIs(Data, Start, Last, TreeLine) then
      Result := True;
    Start := Next;
  end;
end;

// Data without any line that names the mod's folder, line breaks and all. Removed says how many there were.
function WithoutTreeLine(const Data: AnsiString; var Removed: Integer): AnsiString;
var
  Start, Last, Next: Integer;
begin
  Result := '';
  Removed := 0;
  Start := 1;
  while Start <= Length(Data) do
  begin
    LineAt(Data, Start, Last, Next);
    if SpanIs(Data, Start, Last, TreeLine) then
      Removed := Removed + 1
    else
      Result := Result + Copy(Data, Start, Next - Start);
    Start := Next;
  end;
end;

// The line of an ini file that sets Name: the first line with exactly one "=" whose left side is Name. Equals is where the "=" is and Last the line's last byte.
function FindSetting(const Data: AnsiString; const Name: String; var Equals, Last: Integer): Boolean;
var
  Start, LineLast, Next, Index, Count, Where: Integer;
begin
  Result := False;
  Start := 1;
  while (Start <= Length(Data)) and not Result do
  begin
    LineAt(Data, Start, LineLast, Next);
    Count := 0;
    Where := 0;
    for Index := Start to LineLast do
      if ByteAt(Data, Index) = 61 then
      begin
        Count := Count + 1;
        Where := Index;
      end;
    if Count = 1 then
      if SpanIs(Data, Start, Where - 1, Name) then
      begin
        Result := True;
        Equals := Where;
        Last := LineLast;
      end;
    Start := Next;
  end;
end;

function Unfinished(const Folder: String): Boolean;
begin
  Result := (Folder <> '') and FileExists(AddBackslash(Folder) + UnfinishedMark);
end;

// A folder holds the game if FEAR.exe is in it, unless an install into it was cut short.
function HasGame(const Folder: String): Boolean;
begin
  Result := (Folder <> '') and FileExists(AddBackslash(Folder) + 'FEAR.exe') and not Unfinished(Folder);
end;

// The game's folder as GOG's setup recorded it, or the usual place if the game is there; empty if neither holds the game.
function FoundGameFolder(): String;
var
  Folder: String;
begin
  Result := '';
  if RegQueryStringValue(HKLM32, GogKey, 'path', Folder) then
    if HasGame(Folder) then
      Result := RemoveBackslashUnlessRoot(Folder);
  if Result = '' then
    if HasGame(UsualFolder) then
      Result := UsualFolder;
end;

function DefaultGameFolder(Param: String): String;
begin
  Result := FoundGameFolder();
  if Result = '' then
    Result := UsualFolder;
end;

// Whether a switch with no value, like /INSTALLGAME, is on the command line.
function HasSwitch(const Name: String): Boolean;
var
  Index: Integer;
begin
  Result := False;
  for Index := 1 to ParamCount do
    if CompareText(ParamStr(Index), '/' + Name) = 0 then
      Result := True;
end;

function Unquoted(const Text: String): String;
begin
  Result := Trim(Text);
  if Length(Result) >= 2 then
    if (Result[1] = '"') and (Result[Length(Result)] = '"') then
      Result := Copy(Result, 2, Length(Result) - 2);
end;

// A number of bytes in the units Windows itself shows (1 GB is 1024 MB).
function Roomy(Amount: Int64): String;
var
  Tenths: Int64;
begin
  if Amount < 1073741824 then
    Result := IntToStr((Amount + 524288) div 1048576) + ' MB'
  else
  begin
    Tenths := (Amount * 10 + 536870912) div 1073741824;
    Result := IntToStr(Tenths div 10) + '.' + IntToStr(Tenths mod 10) + ' GB';
  end;
end;

// The value of a "key=value" line among the lines the helper wrote; empty if there is none.
function Value(const Lines: TArrayOfString; const Key: String): String;
var
  Index: Integer;
begin
  Result := '';
  for Index := 0 to GetArrayLength(Lines) - 1 do
    if Pos(Key + '=', Lines[Index]) = 1 then
    begin
      Result := Copy(Lines[Index], Length(Key) + 2, Length(Lines[Index]));
      exit;
    end;
end;

// Setup's helper program, taken out into setup's own temporary folder the first time it is needed.
function Helper(): String;
begin
  Result := ExpandConstant('{tmp}\fear_access_wizard_helper.exe');
  if not FileExists(Result) then
    ExtractTemporaryFile('fear_access_wizard_helper.exe');
end;

// The Which-th number of a version like 0.0.22; 0 if it has none there.
function VersionPart(const Version: String; Which: Integer): Integer;
var
  Index, Part: Integer;
  Digits: String;
begin
  Part := 1;
  Digits := '';
  for Index := 1 to Length(Version) do
    if Version[Index] = '.' then
      Part := Part + 1
    else if Part = Which then
      Digits := Digits + Version[Index];
  Result := StrToIntDef(Digits, 0);
end;

// Below 0 if version First is older than Second, above 0 if newer, 0 if they are the same.
function CompareVersions(const First, Second: String): Integer;
var
  Which: Integer;
begin
  Result := 0;
  for Which := 1 to 3 do
    if Result = 0 then
      Result := VersionPart(First, Which) - VersionPart(Second, Which);
end;

// Takes the first word off the front of Text: letters, digits and signs up to the next blank or the end of a C string.
function NextWord(var Text: String): String;
var
  Index: Integer;
begin
  Index := 1;
  while (Index <= Length(Text)) and (Text[Index] > ' ') and (Text[Index] < #127) do
    Index := Index + 1;
  Result := Copy(Text, 1, Index - 1);
  Text := Copy(Text, Index + 1, Length(Text));
end;

// Which build of the mod is in a game folder. False if there is none. Builds since 0.0.22 say it themselves, in the words "fear_access_build" followed by the version, the build number (how many commits the source had), the commit and its date; older ones only have their version in the line they log. SameBuild says the plugin there is, byte for byte, the one this setup carries.
function ModIn(const Folder: String; var Version, Commit, Date: String; var Number: Integer; var SameBuild: Boolean): Boolean;
var
  Path, Text: String;
  Data, Rest: AnsiString;
  At, Index, Tries: Integer;
begin
  Version := '';
  Commit := '';
  Date := '';
  Number := 0;
  SameBuild := False;
  Path := AddBackslash(Folder) + 'scripts\fear_access.asi';
  Result := (Folder <> '') and FileExists(Path);
  if not Result then
    exit;
  try
    SameBuild := CompareText(GetSHA256OfFile(Path), '{#AsiSha256}') = 0;
  except
    Log('Could not work out the SHA-256 of ' + Path + ': ' + GetExceptionMessage);
  end;
  if not LoadStringFromFile(Path, Data) then
    exit;
  At := Pos(Bytes('fear_access_build '), Data);
  if At > 0 then
  begin
    Text := String(Copy(Data, At + 18, 100));
    Version := NextWord(Text);
    Number := StrToIntDef(NextWord(Text), 0);
    Commit := NextWord(Text);
    Date := NextWord(Text);
    exit;
  end;

  // An older build: the first "0.0." followed by digits and " (" is the version line.
  Rest := Data;
  Tries := 0;
  while (Version = '') and (Tries < 200) do
  begin
    At := Pos(Bytes('0.0.'), Rest);
    if At = 0 then
      break;
    Text := String(Copy(Rest, At, 12));
    Index := 5;
    while (Index <= Length(Text)) and (Text[Index] >= '0') and (Text[Index] <= '9') do
      Index := Index + 1;
    if (Index > 5) and (Copy(Text, Index, 2) = ' (') then
      Version := Copy(Text, 1, Index - 1);
    Delete(Rest, 1, At + 3);
    Tries := Tries + 1;
  end;
end;

// Below 0 if a build is older than the one this setup carries, above 0 if it is newer: by version, and within one version by build number.
function AgainstThis(const Version: String; Number: Integer): Integer;
begin
  Result := CompareVersions(Version, '{#ModVersion}');
  if (Result = 0) and (Number > 0) and ({#BuildNumber} > 0) then
    Result := Number - {#BuildNumber};
end;

// What happens to the mod in a game folder when this setup installs there, in a sentence or two for the player.
function ModPlan(const Folder: String): String;
var
  Version, Commit, Date, There, This: String;
  Number, Order: Integer;
  SameBuild: Boolean;
begin
  This := '{#ModVersion} (build {#BuildNumber}, commit {#BuildCommit}, {#BuildDate})';
  if not ModIn(Folder, Version, Commit, Date, Number, SameBuild) then
    Result := '{#AppName} ' + This + ' will be installed.'
  else if SameBuild then
    Result := 'This same build of {#AppName}, ' + This + ', is already there. Its files will be put in again.'
  else if Version = '' then
    Result := 'A build of {#AppName} is there whose version Setup can''t read. It will be replaced by ' + This + '.'
  else
  begin
    There := '{#AppName} ' + Version;
    if Commit <> '' then
      There := There + ' (build ' + IntToStr(Number) + ', commit ' + Commit + ', ' + Date + ')';
    Order := AgainstThis(Version, Number);
    if Order < 0 then
      Result := There + ' is there. It will be updated to ' + This + '.'
    else if Order > 0 then
      Result := There + ' is there, which is newer than the ' + This + ' this setup carries. Installing puts the older one back.'
    else
      Result := There + ' is there, another build of the same version. It will be replaced by ' + This + '.';
  end;
end;

// Whether this setup was fetched and started by an older one.
function WasFetched(): Boolean;
begin
  Result := (ExpandConstant('{param:ORIGIN|}') <> '') and (CompareText(ExtractFileName(RemoveBackslashUnlessRoot(ExpandConstant('{src}'))), FetchedFolder) = 0);
end;

// The folder the player started setup from. A fetched setup lies in a temporary folder, so for that one it is the folder of the setup that fetched it: GOG's files may be there.
function SetupFolder(): String;
begin
  if WasFetched() then
    Result := ExpandConstant('{param:ORIGIN|}')
  else
    Result := ExpandConstant('{src}');
end;

// The setup file of GOG's for the game that lies in a folder; empty if none does. GOG names it setup_f.e.a.r._platinum_collection_ and a version (older ones setup_fear_). If several are there, the one whose name sorts last is taken, which is the newest.
function GogSetupIn(const Folder: String): String;
var
  Found: TFindRec;
  Round: Integer;
  Mask: String;
begin
  Result := '';
  for Round := 1 to 2 do
    if Result = '' then
    begin
      if Round = 1 then
        Mask := 'setup_f.e.a.r*.exe'
      else
        Mask := 'setup_fear*.exe';
      if FindFirst(AddBackslash(Folder) + Mask, Found) then
      try
        repeat
          if (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) = 0 then
            if (Result = '') or (CompareText(Found.Name, ExtractFileName(Result)) > 0) then
              Result := AddBackslash(Folder) + Found.Name;
        until not FindNext(Found);
      finally
        FindClose(Found);
      end;
    end;
end;

// The same, looking in the folder and in the folders right inside it (the first two hundred of them, so a huge folder can't hold setup up).
function GogSetupUnder(const Folder: String): String;
var
  Found: TFindRec;
  Count: Integer;
begin
  Result := GogSetupIn(Folder);
  if Result <> '' then
    exit;
  Count := 0;
  if FindFirst(AddBackslash(Folder) + '*', Found) then
  try
    repeat
      if ((Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0) and (Found.Name <> '.') and (Found.Name <> '..') then
      begin
        Count := Count + 1;
        Result := GogSetupIn(AddBackslash(Folder) + Found.Name);
      end;
    until (Result <> '') or (Count >= 200) or not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

// GOG's setup of the game, looked for near this setup: its own folder and the folders in it, the folder above and the folders in that, then the Downloads folder. No drive is searched through.
function FindGogSetup(): String;
var
  Source, Above, Home: String;
begin
  Source := RemoveBackslashUnlessRoot(SetupFolder());
  Result := GogSetupUnder(Source);
  if Result = '' then
  begin
    Above := ExtractFileDir(Source);
    if (Above <> '') and (CompareText(Above, Source) <> 0) then
      Result := GogSetupUnder(Above);
  end;
  if Result = '' then
  begin
    Home := GetEnv('USERPROFILE');
    if Home <> '' then
      Result := GogSetupIn(AddBackslash(Home) + 'Downloads');
  end;
end;

function IsGogSigner(const Signer: String): Boolean;
var
  Name: String;
begin
  Name := Lowercase(Trim(Signer));
  while Pos('  ', Name) > 0 do
    StringChangeEx(Name, '  ', ' ', True);
  Result := (Pos('gog sp. z o.o', Name) = 1) or (Pos('gog poland sp. z o.o', Name) = 1) or (Pos('gog limited', Name) = 1) or (Pos('gog ltd', Name) = 1);
end;

function IsStandIn(const Product: String): Boolean;
begin
#ifdef TestSetup
  Result := Product = StandInProduct;
#else
  Result := False;
#endif
end;

// What is on record of GOG's build 2.1.0.7 (80111), all of it read from the setup's own files without running it: how many data files it has, their sizes and SHA-256 (taken from a copy whose three files have the MD5 sums the setup itself carries for them), what the game takes on the disk when it is installed (the 137 files of the game, which on a PC with the game have exactly these sizes), and the largest lot of packed pieces it holds in the temporary folder for one file (FEAR.Arch00).
procedure KnownBuild(var Lines: TArrayOfString);
begin
  SetArrayLength(Lines, 9);
  Lines[0] := 'parts=3';
  Lines[1] := 'part1=4293967358';
  Lines[2] := 'part2=4294967294';
  Lines[3] := 'part3=865376709';
  Lines[4] := 'sha256_1=059e9d1a0910d7ee867246eb054574e4e3d77765b13b784d6ccef6a9ee38176e';
  Lines[5] := 'sha256_2=efea3a0cae9212d822b95213fc54ec98fc1f86e245ca56207832785c793de187';
  Lines[6] := 'sha256_3=ef8c8114d975231e5dba81e56d0a07bb6b8c3d9746c5c23d35457aa5b591e1b2';
  Lines[7] := 'game_bytes=16777939672';
  Lines[8] := 'piece_bytes=1727233932';
end;

// Looks at a file that should be GOG's setup of the game, without running it, and fills in what it is. Setup.Fault says why it can't be used, if it can't.
// It is taken for GOG's in one of two ways. Either it is, byte for byte, the build this setup was written against (then its data files must be that build's too). Or Windows finds its signature good, the signer is GOG, and it says it is a setup for F.E.A.R.: another build, whose behaviour when run unseen has not been read.
procedure LookAtGogSetup(const Path: String; var Setup: TGogSetup);
var
  Report, Signature, Product, Hash, Stem, Mark: String;
  Lines, Nothing: TArrayOfString;
  Code, Number, Wanted: Integer;
begin
  Setup.Path := Path;
  Setup.Fault := '';
  Setup.Name := '';
  Setup.Signer := '';
  Setup.Known := False;
  Setup.Expect := Nothing;
  Setup.StandIn := False;
  Setup.Parts := 0;
  Setup.DataBytes := 0;
  Setup.GameBytes := 0;
  Setup.PieceBytes := 0;
  Setup.FetchBytes := 0;
  Setup.PartFiles := '';
  Setup.FetchFiles := '';

  Report := ExpandConstant('{tmp}\gog_setup_report.txt');
  DeleteFile(Report);
  if not Exec(Helper(), 'inspect "' + Path + '" "' + Report + '"', ExpandConstant('{tmp}'), SW_HIDE, ewWaitUntilTerminated, Code) then
  begin
    Setup.Fault := 'Setup couldn''t start its helper program to look at ' + Path + ': ' + SysErrorMessage(Code);
    exit;
  end;
  if not LoadStringsFromFile(Report, Lines) or (Value(Lines, 'done') <> '1') then
  begin
    Setup.Fault := 'Setup couldn''t look at ' + Path + '.';
    exit;
  end;
  if Value(Lines, 'exists') <> '1' then
  begin
    Setup.Fault := 'There is no file ' + Path + '.';
    if (Length(Path) > 2) and (Path[2] = ':') and not DirExists(Copy(Path, 1, 2) + '\') then
      Setup.Fault := Setup.Fault + ' Setup doesn''t see a drive ' + Copy(Path, 1, 2) + '. If that is a network drive, give the file by its network name instead, the one that starts with two backslashes: a setup that runs with an administrator''s rights doesn''t see the letters of network drives.';
    exit;
  end;
  Signature := Value(Lines, 'signature');
  Setup.Signer := Value(Lines, 'signer');
  Product := Value(Lines, 'product');
  Hash := '';
  try
    Hash := GetSHA256OfFile(Path);
  except
    Log('Could not work out the SHA-256 of ' + Path + ': ' + GetExceptionMessage);
  end;
  Log('Looked at ' + Path + ': signature ' + Signature + ', signed by "' + Setup.Signer + '", product "' + Product + '", SHA-256 ' + Hash + ', ' + Value(Lines, 'parts') + ' data files with ' + Value(Lines, 'part_bytes') + ' bytes, ' + Value(Lines, 'virtual_bytes') + ' bytes not on this computer yet.');

  if CompareText(Hash, KnownSetupSha256) = 0 then
  begin
    Setup.Known := True;
    Setup.Name := KnownSetupName;
    KnownBuild(Setup.Expect);
  end
  else if IsStandIn(Product) then
  begin
    // The tests write what their made-up setup installs into a file beside it.
    Setup.StandIn := True;
    Setup.Name := 'the tests'' stand-in for GOG''s setup';
    Setup.Known := LoadStringsFromFile(Path + '.expect', Setup.Expect);
  end
  else if Signature = 'none' then
    Setup.Fault := ExtractFileName(Path) + ' has no signature, so Setup can''t tell whose it is. GOG signs its setup files.'
  else if Signature <> 'valid' then
    Setup.Fault := 'Windows doesn''t accept the signature of ' + ExtractFileName(Path) + ' (' + Signature + '). The file may be damaged or changed. Download it again from your GOG account.'
  else if not IsGogSigner(Setup.Signer) then
    Setup.Fault := ExtractFileName(Path) + ' is signed by ' + Setup.Signer + ', not by GOG.'
  else if Pos('f.e.a.r', Lowercase(Product)) = 0 then
    Setup.Fault := ExtractFileName(Path) + ' is GOG''s setup for ' + Product + ', not for F.E.A.R.'
  else
    Setup.Name := 'another build than the one this setup was made with (version ' + Value(Lines, 'fileversion') + ')';
  if Setup.Fault <> '' then
    exit;

  Setup.Parts := StrToIntDef(Value(Lines, 'parts'), 0);
  Setup.DataBytes := StrToInt64Def(Value(Lines, 'part_bytes'), 0);
  if Setup.Parts = 0 then
  begin
    Setup.Fault := 'The data files of GOG''s setup aren''t beside it. They have the same name as ' + ExtractFileName(Path) + ', ending in -1.bin, -2.bin and so on, and must be in the same folder.';
    exit;
  end;
  if Setup.Known then
  begin
    Wanted := StrToIntDef(Value(Setup.Expect, 'parts'), 0);
    if Setup.Parts <> Wanted then
    begin
      Setup.Fault := 'GOG''s setup has ' + IntToStr(Wanted) + ' data files, ending in -1.bin to -' + IntToStr(Wanted) + '.bin. Setup found ' + IntToStr(Setup.Parts) + ' in a row beside ' + ExtractFileName(Path) + '. All of them must be in the same folder.';
      exit;
    end;
    for Number := 1 to Wanted do
      if Value(Lines, 'part' + IntToStr(Number)) <> Value(Setup.Expect, 'part' + IntToStr(Number)) then
      begin
        Setup.Fault := 'The data file of GOG''s setup that ends in -' + IntToStr(Number) + '.bin has ' + Value(Lines, 'part' + IntToStr(Number)) + ' bytes and should have ' + Value(Setup.Expect, 'part' + IntToStr(Number)) + '. It may not have been downloaded or copied whole.';
        exit;
      end;
    Setup.GameBytes := StrToInt64Def(Value(Setup.Expect, 'game_bytes'), 0);
    Setup.PieceBytes := StrToInt64Def(Value(Setup.Expect, 'piece_bytes'), 0);
  end
  else
  begin
    // For a build that wasn't read, the game's size is judged from the data files, by the known build's proportions.
    Setup.GameBytes := Setup.DataBytes * 1775 div 1000;
    Setup.PieceBytes := Setup.DataBytes div 5;
  end;

  Setup.FetchBytes := StrToInt64Def(Value(Lines, 'virtual_bytes'), 0);
  Stem := Path;
  if CompareText(ExtractFileExt(Stem), '.exe') = 0 then
    Stem := Copy(Stem, 1, Length(Stem) - 4);
  if Value(Lines, 'virtual0') = '1' then
    Setup.FetchFiles := '"' + Path + '"';
  for Number := 1 to Setup.Parts do
  begin
    Mark := '"' + Stem + '-' + IntToStr(Number) + '.bin"';
    if Setup.PartFiles = '' then
      Setup.PartFiles := Mark
    else
      Setup.PartFiles := Setup.PartFiles + ' ' + Mark;
    if Value(Lines, 'virtual' + IntToStr(Number)) = '1' then
    begin
      if Setup.FetchFiles = '' then
        Setup.FetchFiles := Mark
      else
        Setup.FetchFiles := Setup.FetchFiles + ' ' + Mark;
    end;
  end;
  if Setup.FetchFiles = '' then
    Setup.FetchBytes := 0;
end;

// How much room a drive has. A test setup can be told what to answer.
function FreeOn(const Drive: String; var Free: Int64): Boolean;
var
  Total: Int64;
begin
#ifdef TestSetup
  if ExpandConstant('{param:TESTFREE|}') <> '' then
  begin
    Free := StrToInt64Def(ExpandConstant('{param:TESTFREE|}'), 0);
    Result := True;
    exit;
  end;
#endif
  Result := GetSpaceOnDisk64(AddBackslash(Drive), Free, Total);
end;

// The bytes of every file in a folder and the folders inside it.
function TreeBytes(const Folder: String; Depth: Integer): Int64;
var
  Found: TFindRec;
  High, Low: Int64;
begin
  Result := 0;
  if Depth > 20 then
    exit;
  if FindFirst(AddBackslash(Folder) + '*', Found) then
  try
    repeat
      if (Found.Name <> '.') and (Found.Name <> '..') then
      begin
        if (Found.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then
          Result := Result + TreeBytes(AddBackslash(Folder) + Found.Name, Depth + 1)
        else
        begin
          High := Found.SizeHigh;
          Low := Found.SizeLow;
          Result := Result + High * 4294967296 + Low;
        end;
      end;
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

function FolderEmpty(const Folder: String): Boolean;
var
  Found: TFindRec;
begin
  Result := True;
  if FindFirst(AddBackslash(Folder) + '*', Found) then
  try
    repeat
      if (Found.Name <> '.') and (Found.Name <> '..') then
        Result := False;
    until not Result or not FindNext(Found);
  finally
    FindClose(Found);
  end;
end;

// What is wrong with a folder as the place to install the game into; empty if nothing is. Tight gets a sentence when there is room, but none to spare.
// The folder must be empty or not there yet, or hold nothing but an install of this setup's that didn't finish (which is removed first).
// Room is needed in up to three places: the game's drive (the game, plus a little), the drive with the temporary folder (GOG's setup unpacks packed pieces of each file there before joining them; at least the largest file's, at most all the data files), and the cloud folder's drive (if a cloud folder still has to bring GOG's files onto this computer).
function NewGameFolderFault(const Folder: String; const Setup: TGogSetup; var Tight: String): String;
var
  Target, Work, Cloud, Drive, Why: String;
  Least, Most, Free: Int64;
  Index: Integer;
begin
  Result := '';
  Tight := '';
  Target := Uppercase(ExtractFileDrive(Folder));
  if (Length(Target) <> 2) or (Length(Folder) < 4) then
    Result := 'Give a folder on one of this computer''s own drives for the game, such as ' + UsualFolder + '.'
  else if (Target[2] <> ':') or (Folder[3] <> '\') then
    Result := 'Give a folder on one of this computer''s own drives for the game, such as ' + UsualFolder + '.'
  else if Length(Folder) > 200 then
    Result := 'That folder''s name is too long for the game. Give a shorter one.'
  else if not DirExists(Target + '\') then
    Result := 'There is no drive ' + Target + ' on this computer.'
  else if FileExists(Folder) then
    Result := Folder + ' is a file, not a folder.'
  else if HasGame(Folder) then
    Result := 'F.E.A.R. is already in ' + Folder + '. Choose Back, and say there that the game is already installed.';
  if Result = '' then
    for Index := 4 to Length(Folder) do
      if Pos(Folder[Index], '/:*?"<>|') > 0 then
        Result := 'A folder''s name can''t have ' + Folder[Index] + ' in it.';
  if Result <> '' then
    exit;

  if DirExists(Folder) and not Unfinished(Folder) and not FolderEmpty(Folder) then
  begin
    Result := 'The folder ' + Folder + ' has something in it. To install the game, Setup needs a folder that is empty or doesn''t exist yet.';
    exit;
  end;

  Work := Uppercase(ExtractFileDrive(ExpandConstant('{tmp}')));
  Cloud := '';
  if Setup.FetchBytes > 0 then
    Cloud := Uppercase(ExtractFileDrive(Setup.Path));
  for Index := 1 to 3 do
  begin
    Drive := Target;
    if Index = 2 then
      Drive := Work;
    if Index = 3 then
      Drive := Cloud;
    if Drive = '' then
      continue;
    if (Index = 2) and (Drive = Target) then
      continue;
    if (Index = 3) and ((Drive = Target) or (Drive = Work)) then
      continue;
    Least := 0;
    Most := 0;
    Why := '';
    if Drive = Target then
    begin
      Least := Least + Setup.GameBytes + 536870912;
      Most := Most + Setup.GameBytes + 536870912;
      Why := 'the game takes ' + Roomy(Setup.GameBytes);
    end;
    if Drive = Work then
    begin
      Least := Least + Setup.PieceBytes + 268435456;
      Most := Most + Setup.DataBytes;
      if Why <> '' then
        Why := Why + ', and ';
      Why := Why + 'GOG''s setup keeps packed pieces of the game in the temporary folder while it works';
    end;
    if Drive = Cloud then
    begin
      Least := Least + Setup.FetchBytes;
      Most := Most + Setup.FetchBytes;
      if Why <> '' then
        Why := Why + ', and ';
      Why := Why + 'the cloud folder first has to bring ' + Roomy(Setup.FetchBytes) + ' of GOG''s setup files onto this computer';
    end;
    if not FreeOn(Drive, Free) then
    begin
      if Drive = Target then
      begin
        Result := 'Setup can''t tell how much room drive ' + Drive + ' has.';
        exit;
      end;
      continue;
    end;

    // What an install that didn't finish left in the folder is removed first, so its room counts as free.
    if (Drive = Target) and Unfinished(Folder) then
      Free := Free + TreeBytes(Folder, 0);
    if Free < Least then
    begin
      Result := 'Drive ' + Drive + ' has ' + Roomy(Free) + ' free, and at least ' + Roomy(Least) + ' are needed there: ' + Why + '.';
      exit;
    end;
    if (Free < Most) and (Tight = '') then
      Tight := 'Drive ' + Drive + ' has ' + Roomy(Free) + ' free. That should be enough, but GOG''s setup may need up to ' + Roomy(Most) + ' there while it works.';
  end;
end;

// What is wrong with a folder as the place to install the mod into, in words for the player; empty if nothing is.
function FolderFault(const Folder: String): String;
var
  Data: AnsiString;
  Equals, Last: Integer;
  Inside: String;
begin
  Result := '';
  Inside := AddBackslash(Folder);
  if Unfinished(Folder) then
    Result := 'What is in ' + Folder + ' is from an install of F.E.A.R. that didn''t finish, so it is not a whole game. Choose Back and have Setup install the game: that removes it first. Or give another folder.'
  else if not HasGame(Folder) then
    Result := 'There is no FEAR.exe in ' + Folder + '.' + #13#10 + #13#10 + 'Give the folder F.E.A.R. is installed in. GOG''s setup usually puts the game in ' + UsualFolder + '. If the game isn''t installed, Setup can install it from GOG''s setup files: choose Back to get that choice.'
  else if not FileExists(Inside + 'Default.archcfg') then
    Result := 'The game in ' + Folder + ' has no Default.archcfg, its list of archives, so the mod''s sounds can''t be added to it. Is this a full copy of the game?'
  else if not FileExists(Inside + 'dxwrapper.dll') or not FileExists(Inside + 'dxwrapper.ini') then
    Result := 'This copy of F.E.A.R. has no DxWrapper (the files dxwrapper.dll and dxwrapper.ini), which is what loads the mod. GOG''s release of the game has it. The mod can''t be installed into this copy yet.'
  else if not LoadStringFromFile(Inside + 'dxwrapper.ini', Data) then
    Result := 'Setup can''t read dxwrapper.ini in ' + Folder + '.'
  else if not FindSetting(Data, 'loadplugins', Equals, Last) then
    Result := 'The file dxwrapper.ini in ' + Folder + ' has no LoadPlugins line, so nothing there would load the mod. Is this GOG''s release of the game?';
end;

// Whether the game is running, by asking Windows for its processes. If Windows can't be asked, the answer is no, and the check that the mod's files can be written still catches a running game.
function GameRunning(): Boolean;
var
  Locator, Service, Found: Variant;
begin
  Result := False;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Service := Locator.ConnectServer('.', 'root\CIMV2');
    Found := Service.ExecQuery('SELECT ProcessId FROM Win32_Process WHERE Name = "FEAR.exe" OR Name = "FEARMP.exe"');
    Result := Found.Count > 0;
  except
    Log('Could not ask Windows whether the game is running: ' + GetExceptionMessage);
  end;
end;

function CanWrite(const Path: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := True;
  if not FileExists(Path) then
    exit;
  try
    Stream := TFileStream.Create(Path, fmOpenReadWrite or fmShareDenyNone);
    Stream.Free;
  except
    Result := False;
  end;
end;

function WriteFault(const Folder: String): String;
var
  Inside: String;
begin
  Result := '';
  Inside := AddBackslash(Folder);
  if not CanWrite(Inside + 'scripts\fear_access.asi') then
    Result := 'The mod''s files in ' + Inside + 'scripts are in use, so Setup can''t replace them. Close F.E.A.R. and try again.'
  else if not CanWrite(Inside + 'Default.archcfg') then
    Result := 'Setup can''t write to Default.archcfg in ' + Folder + '. The file may be marked read-only, or another program has it open.'
  else if not CanWrite(Inside + 'dxwrapper.ini') then
    Result := 'Setup can''t write to dxwrapper.ini in ' + Folder + '. The file may be marked read-only, or another program has it open.';
end;

// Asks the player to close the game for as long as it runs. False if they give up (or nobody can be asked, in a silent run).
function WaitForGameClosed(const Doing: String): Boolean;
begin
  Result := True;
  while Result and GameRunning() do
    if SuppressibleMsgBox('F.E.A.R. is running, and ' + Doing + ' while it runs.' + #13#10 + #13#10 + 'Close the game, then choose Retry.', mbError, MB_RETRYCANCEL, IDCANCEL) = IDCANCEL then
      Result := False;
end;

// How long is left, judged from how fast it has gone so far. Empty until there is enough to judge from.
function TimeLeft(Done, Total, Elapsed: Int64): String;
var
  Seconds: Int64;
begin
  Result := '';
  if (Elapsed < 20) or (Done < 104857600) or (Done >= Total) then
    exit;
  Seconds := ((Total - Done) div 1024) * Elapsed div (Done div 1024);
  if Seconds < 90 then
    Result := ' About a minute left.'
  else
    Result := ' About ' + IntToStr((Seconds + 30) div 60) + ' minutes left.';
end;

// Whether what the helper says right now still allows a stop. GOG's setup is only ever ended while it copies the game's files. Its last steps (the game's entries in Windows, DirectX 9, the shortcuts) are left alone: ended half way, they would leave Windows saying things that aren't so. So a stop is refused from a little before the last file on: the helper's count is up to a second behind.
function CanStopNow(): Boolean;
var
  Lines: TArrayOfString;
  Done: Int64;
begin
  Result := StopAllowed;
  if FollowKind <> InstallingFiles then
    exit;
  if not LoadStringsFromFile(HelperStatus, Lines) then
    exit;
  Done := StrToInt64Def(Value(Lines, 'bytes'), 0);
  Result := (Value(Lines, 'past_install') <> '1') and ((FollowTotal <= 0) or (Done < FollowTotal - FollowMargin));
end;

procedure StopChosen(Sender: TObject);
begin
  if StopAsked or StopBusy or not HelperRunning then
    exit;
  StopBusy := True;
  try
    if not StopAllowed then
      MsgBox('This step can''t be stopped half way. It should be over in a minute or two.', mbInformation, MB_OK)
    else if MsgBox(StopQuestion, mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
    begin
      // The work went on while the question stood open.
      if CanStopNow() then
        StopAsked := True
      else
        MsgBox('While that question stood open, GOG''s setup got to its last steps, which can''t be stopped half way. It is left to finish.', mbInformation, MB_OK);
    end;
  finally
    StopBusy := False;
  end;
end;

// Follows the helper while it works, through the status file it keeps, and shows on the progress page how far it is. Kind says which job it is doing: reading GOG's files through, running GOG's setup, or running GOG's uninstaller. Returns how it ended: done, stopped, failed, failed_to_start, or lost (the helper stopped answering). Lines holds the helper's last word.
// A screen reader says the name of the button that has the focus again whenever that name changes, so the Stop button's name carries the state: every ten percent, the last steps, a window of GOG's that needs an answer. The window's title has the percent too.
function Follow(Kind: Integer; var Lines: TArrayOfString): String;
var
  Fresh: TArrayOfString;
  State, Window, Logged, Blank, First, Second, Note, Button, Title, ShownTitle, Question: String;
  Beat, LastBeat, Done, LastDone, Total, Elapsed, Tick, After, StartAt, BeatAt, ChangeAt, IdleSeconds, NextQuestion, Percent: Int64;
  StopSent, Past, Late: Boolean;
begin
  State := 'running';
  LastBeat := -1;
  LastDone := -1;
  Tick := TickCount();
  StartAt := Tick;
  BeatAt := Tick;
  ChangeAt := Tick;
  NextQuestion := 600;
  StopSent := False;
  StopAsked := False;
  StopLate := False;
  StopAllowed := Kind <> RemovingFiles;
  FollowKind := Kind;
  FollowTotal := 0;
  FollowMargin := 0;
  Logged := '';
  Window := '';
  Blank := '';
  ShownTitle := '';
  Done := 0;
  Total := 0;
  Elapsed := 0;
  Past := False;
  Late := False;
  if Kind = InstallingFiles then
  begin
    Total := Gog.GameBytes;
    FollowTotal := Total;
    FollowMargin := Total div 16;
    if FollowMargin > 1073741824 then
      FollowMargin := 1073741824;
  end;
  HelperRunning := True;
  while State = 'running' do
  begin
    WaitAwake(150);
    Tick := TickCount();
    if Tick < BeatAt then
    begin
      // Windows' counter of milliseconds started again from nothing.
      StartAt := Tick;
      BeatAt := Tick;
      ChangeAt := Tick;
    end;
    if FileExists(HelperStatus) then
      if LoadStringsFromFile(HelperStatus, Fresh) then
        if Value(Fresh, 'state') <> '' then
        begin
          Lines := Fresh;
          State := Value(Lines, 'state');
          Beat := StrToInt64Def(Value(Lines, 'beat'), 0);
          if Beat <> LastBeat then
          begin
            LastBeat := Beat;
            BeatAt := Tick;
          end;
          Done := StrToInt64Def(Value(Lines, 'bytes'), 0);
          Elapsed := StrToInt64Def(Value(Lines, 'elapsed'), 0);
          Window := Value(Lines, 'window');
          Past := Value(Lines, 'past_install') = '1';
          if Kind = ReadingFiles then
            Total := StrToInt64Def(Value(Lines, 'total'), 0);
          if Value(Lines, 'blank_windows') <> Blank then
          begin
            Blank := Value(Lines, 'blank_windows');
            if Blank <> '' then
              Log('Windows with nothing to read in them belong to what the helper runs (how many, and the first one''s class): ' + Blank);
          end;
        end;
    if (State = 'running') and (Tick - BeatAt > 30000) then
      State := 'lost';
    if Done <> LastDone then
    begin
      LastDone := Done;
      ChangeAt := Tick;
    end;
    IdleSeconds := (Tick - ChangeAt) div 1000;

    Percent := 0;
    if Total > 0 then
      Percent := (Done * 100) div Total;
    if Percent > 99 then
      Percent := 99;
    Second := '';
    Note := '';
    Button := '&Stop';
    if Kind = ReadingFiles then
    begin
      if Gog.FetchBytes > 0 then
      begin
        First := 'Getting and checking GOG''s setup files: ' + IntToStr(Percent) + ' percent.';
        Note := 'The files are in a cloud folder. Its own program downloads them as they are read, so this can stand still for a while.';
      end
      else
        First := 'Checking GOG''s setup files: ' + IntToStr(Percent) + ' percent.';
      Second := Roomy(Done) + ' of ' + Roomy(Total) + ' read.';
      Title := IntToStr(Percent) + ' percent, checking GOG''s setup files';
      if Percent >= 10 then
        Button := '&Stop (' + IntToStr((Percent div 10) * 10) + ' percent checked)';
    end
    else if Kind = InstallingFiles then
    begin
      Late := Past or ((Total > 0) and (Done >= Total));
      StopAllowed := not Past and ((Total <= 0) or (Done < Total - FollowMargin));
      if Late then
      begin
        First := 'Installing F.E.A.R.: finishing.';
        Second := 'The game''s files are copied.';
        Note := 'GOG''s setup is doing its last steps: the game''s entries in Windows, its shortcuts, and DirectX 9 if this computer needs it. That takes a minute or two.';
        Title := 'Finishing the install of F.E.A.R.';
        Button := '&Stop (finishing, can''t be stopped now)';
      end
      else
      begin
        First := 'Installing F.E.A.R.: ' + IntToStr(Percent) + ' percent.';
        Second := Roomy(Done) + ' of ' + Roomy(Total) + ' copied.' + TimeLeft(Done, Total, Elapsed);
        Title := IntToStr(Percent) + ' percent, installing F.E.A.R.';
        if Percent >= 10 then
          Button := '&Stop (' + IntToStr((Percent div 10) * 10) + ' percent installed)';
      end;
    end
    else
    begin
      First := 'Removing what GOG''s setup installed.';
      Title := 'Removing what GOG''s setup installed';
      Button := 'Removing what GOG''s setup installed (can''t be stopped)';
    end;
    if Window <> Logged then
    begin
      Logged := Window;
      if Window <> '' then
        Log('A window has come up from what the helper runs: ' + Window);
    end;
    if Window <> '' then
    begin
      Note := 'GOG''s setup has put a window on the screen that may need an answer. Alt+Tab reaches it. It says: ' + Window;
      Button := '&Stop (GOG''s setup is asking something, Alt+Tab reaches it)';
    end;
    if StopSent then
      Second := 'Stopping.';
    ShowWork(First, Second);
    if WorkNote.Caption <> Note then
      WorkNote.Caption := Note;
    if StopButton.Caption <> Button then
      StopButton.Caption := Button;
    if Kind = RemovingFiles then
      WorkPage.SetProgress(0, 0)
    else
      WorkPage.SetProgress(Percent, 100);
    if Title <> ShownTitle then
    begin
      ShownTitle := Title;
      WizardForm.Caption := Title + ' - ' + PlainCaption;
    end;

    // Nothing moving for a long time. The person is asked; with nobody to ask it is given half an hour (two hours for reading, since a cloud folder may download a whole file before any of it can be read). GOG's uninstaller gets ten minutes.
    if (State = 'running') and not StopSent and not StopAsked then
    begin
      if Kind = RemovingFiles then
      begin
        if (Tick - StartAt) div 1000 >= 600 then
        begin
          Log('GOG''s uninstaller has run for ten minutes, so it is ended.');
          StopAsked := True;
        end;
      end
      else if WizardSilent then
      begin
        if ((Kind = InstallingFiles) and (IdleSeconds >= 1800)) or ((Kind = ReadingFiles) and (IdleSeconds >= 7200)) then
        begin
          Log('Nothing has moved for ' + IntToStr(IdleSeconds div 60) + ' minutes, so it is stopped.');
          StopLate := (Kind = InstallingFiles) and Late;
          StopAsked := True;
        end;
      end
      else if (Kind = InstallingFiles) and (IdleSeconds >= NextQuestion) then
      begin
        NextQuestion := IdleSeconds + 600;
        if Late then
          Question := 'GOG''s setup has been at its last steps for ' + IntToStr(IdleSeconds div 60) + ' minutes, far longer than they should take. It may be stuck.' + LineBreaks + 'Keep waiting? Yes waits on. No ends GOG''s setup and keeps the game as it is: its files are all copied, but its shortcuts or DirectX 9 may be missing.'
        else
          Question := 'Nothing has been copied for ' + IntToStr(IdleSeconds div 60) + ' minutes. GOG''s setup may be stuck.' + LineBreaks + 'Keep waiting? Yes waits on. No stops it and removes what it has copied.';
        Log('Asking: ' + Question);
        if MsgBox(Question, mbConfirmation, MB_YESNO) = IDNO then
        begin
          StopLate := Late;
          StopAsked := True;
        end;
      end;
    end;
    if StopAsked and not StopSent then
    begin
      SaveStringToFile(HelperStop, 'stop', False);
      StopSent := True;
      Log('Told the helper to stop.');
    end;

    // A question that stood open while the helper went on must not make it look lost.
    After := TickCount();
    if After - Tick > 5000 then
      BeatAt := After;
  end;
  HelperRunning := False;
  Result := State;
end;

procedure LogTail(const Path: String);
var
  Lines: TArrayOfString;
  Index, First: Integer;
begin
  if not LoadStringsFromFile(Path, Lines) then
    exit;
  First := GetArrayLength(Lines) - 30;
  if First < 0 then
    First := 0;
  for Index := First to GetArrayLength(Lines) - 1 do
    Log('  the log of GOG''s setup: ' + Lines[Index]);
end;

// Reads GOG's files through before anything is installed. For the build on record, all its data files are read and their SHA-256 compared with the record: GOG's own setup checks them only when its wizard is shown, which it isn't here, and a damaged file would otherwise show as a broken game a quarter of an hour later. For another build, only files a cloud folder hasn't brought onto this computer yet are read, which brings them. Empty if all is well, else what went wrong.
function ReadGogFiles(): String;
var
  Lines: TArrayOfString;
  State, Files, Options, Got, Wanted: String;
  Code, Number: Integer;
begin
  Result := '';
  if Gog.Known then
  begin
    Files := Gog.PartFiles;
    Options := ' /HASH=1';
  end
  else
  begin
    Files := Gog.FetchFiles;
    Options := '';
  end;
  if Files = '' then
    exit;
#ifdef TestSetup
  if ExpandConstant('{param:TESTPACE|}') <> '' then
    Options := Options + ' /PACE=' + IntToStr(StrToIntDef(ExpandConstant('{param:TESTPACE|}'), 0));
#endif
  HelperStatus := ExpandConstant('{tmp}\read_status.txt');
  HelperStop := ExpandConstant('{tmp}\read_stop');
  DeleteFile(HelperStatus);
  DeleteFile(HelperStop);
  StopQuestion := 'Stop checking GOG''s setup files?' + LineBreaks + 'Yes stops. Nothing has been installed yet. No goes on.';
  Log('Reading GOG''s setup files through (' + Roomy(Gog.FetchBytes) + ' of them are in a cloud folder and not on this computer yet): ' + Files);
  if not Exec(Helper(), 'fetch /STATUS="' + HelperStatus + '" /STOP="' + HelperStop + '" /PARENT=' + IntToStr(ProcessId()) + Options + ' ' + Files, ExpandConstant('{tmp}'), SW_HIDE, ewNoWait, Code) then
  begin
    Result := 'Setup couldn''t start its helper program: ' + SysErrorMessage(Code) + ' Nothing was installed.';
    exit;
  end;
  State := Follow(ReadingFiles, Lines);

  // A stop that was confirmed just as the last file went through still counts: the person said stop, so nothing is run.
  if (State = 'done') and StopAsked then
    State := 'stopped';
  Log('Reading the files through ended as: ' + State + ' ' + Value(Lines, 'error'));
  if State = 'done' then
  begin
    if Gog.Known then
      for Number := 1 to Gog.Parts do
      begin
        Got := Value(Lines, 'sha256_' + IntToStr(Number));
        Wanted := Value(Gog.Expect, 'sha256_' + IntToStr(Number));
        Log('Data file ' + IntToStr(Number) + ': SHA-256 ' + Got + ', on record ' + Wanted + '.');
        if (Wanted <> '') and (CompareText(Got, Wanted) <> 0) then
        begin
          Result := 'The data file of GOG''s setup that ends in -' + IntToStr(Number) + '.bin is damaged: what is in it is not what GOG made. Download it again from your GOG account. Nothing was installed.';
          exit;
        end;
      end;
  end
  else if State = 'stopped' then
    Result := 'You stopped Setup while it was checking GOG''s setup files. Nothing was installed.'
  else if State = 'failed' then
    Result := 'Setup couldn''t read ' + Value(Lines, 'file') + ' (' + Value(Lines, 'error') + '). If it is in a cloud folder, check that the cloud folder''s program is running and signed in. Nothing was installed.'
  else
  begin
    SaveStringToFile(HelperStop, 'stop', False);
    Result := 'Setup lost touch with its helper program while it was checking GOG''s setup files. Nothing was installed.';
  end;
end;

// What a game folder is missing after GOG's setup said it was done; empty if what the mod needs is there.
function NewGameFault(const Folder: String): String;
var
  Data: AnsiString;
  Equals, Last: Integer;
  Inside: String;
begin
  Result := '';
  Inside := AddBackslash(Folder);
  if not FileExists(Inside + 'FEAR.exe') then
    Result := 'FEAR.exe is not in ' + Folder
  else if not FileExists(Inside + 'Default.archcfg') then
    Result := 'Default.archcfg, the game''s list of archives, is not in ' + Folder
  else if not FileExists(Inside + 'dxwrapper.dll') or not FileExists(Inside + 'dxwrapper.ini') then
    Result := 'DxWrapper, which loads the mod, is not in ' + Folder
  else if not LoadStringFromFile(Inside + 'dxwrapper.ini', Data) then
    Result := 'dxwrapper.ini in ' + Folder + ' can''t be read'
  else if not FindSetting(Data, 'loadplugins', Equals, Last) then
    Result := 'dxwrapper.ini in ' + Folder + ' has no LoadPlugins line';
end;

// Takes out a game that GOG's setup put into Folder, whole or in part. If the install got far enough to have GOG's own uninstaller with its list, that runs first, unseen, as GOG's setup itself does it when it gives up: it also takes out the game's entries in Windows and its shortcuts. It is only run if it carries GOG's signature. Whatever is then left in the folder is deleted. Only ever called for a folder that was empty or not there before the install into it began.
procedure RemoveGame(const Folder: String; KeepFolder: Boolean);
var
  Uninstaller, Report, State: String;
  Lines: TArrayOfString;
  Code: Integer;
  Trusted: Boolean;
begin
  Uninstaller := AddBackslash(Folder) + 'unins000.exe';
  if FileExists(Uninstaller) and FileExists(AddBackslash(Folder) + 'unins000.dat') then
  begin
    Trusted := False;
    Report := ExpandConstant('{tmp}\uninstaller_report.txt');
    DeleteFile(Report);
    if Exec(Helper(), 'inspect "' + Uninstaller + '" "' + Report + '"', ExpandConstant('{tmp}'), SW_HIDE, ewWaitUntilTerminated, Code) then
      if LoadStringsFromFile(Report, Lines) then
        Trusted := (Value(Lines, 'signature') = 'valid') and IsGogSigner(Value(Lines, 'signer'));
    if Gog.StandIn then
      Trusted := True;
    if not Trusted then
      Log('The uninstaller in ' + Folder + ' does not carry GOG''s signature, so it is not run.')
    else
    begin
      HelperStatus := ExpandConstant('{tmp}\remove_status.txt');
      HelperStop := ExpandConstant('{tmp}\remove_stop');
      DeleteFile(HelperStatus);
      DeleteFile(HelperStop);
      Log('Running GOG''s uninstaller, ' + Uninstaller + ', unseen.');
      if Exec(Helper(), 'run /STATUS="' + HelperStatus + '" /STOP="' + HelperStop + '" /PARENT=' + IntToStr(ProcessId()) + ' -- "' + Uninstaller + '" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART', ExpandConstant('{tmp}'), SW_HIDE, ewNoWait, Code) then
      begin
        State := Follow(RemovingFiles, Lines);
        Log('GOG''s uninstaller ended as: ' + State + ', exit code ' + Value(Lines, 'exit') + '.');
        if State = 'lost' then
          SaveStringToFile(HelperStop, 'stop', False);
      end
      else
        Log('The helper couldn''t be started to run GOG''s uninstaller: ' + SysErrorMessage(Code));
    end;
  end;
  if DirExists(Folder) then
    DelTree(Folder, not KeepFolder, True, True);
end;

// Runs GOG's setup with no window, into Folder, and waits for it. Empty if the game is installed, else what went wrong (and then what it had copied is removed, since the folder was empty or not there before).
// The switches: /VERYSILENT shows no wizard and no progress window, /SP- no question at the start, /SUPPRESSMSGBOXES answers its own message boxes with their defaults, /NORESTART never restarts Windows, /NOCANCEL takes away its Cancel, /LANG picks its English texts instead of asking, /DIR is where the game goes, /LOG keeps what it did. By its script it then skips its own pages, accepts its licence box by itself, makes its shortcuts, installs DirectX 9 if the computer has none from an earlier GOG game, and ends without starting the game.
function RunGogSetup(const Folder: String): String;
var
  Lines: TArrayOfString;
  State, Missing, Left: String;
  Code, ExitCode: Integer;
  WasThere, Remove: Boolean;
  Copied: Int64;
begin
  Result := '';
  LateNote := '';
  WasThere := DirExists(Folder);
  if Unfinished(Folder) then
  begin
    Log('Removing what an install that didn''t finish left in ' + Folder + '.');
    ShowWork('Removing what is left of the install that didn''t finish.', '');
    RemoveGame(Folder, True);
    if not FolderEmpty(Folder) then
    begin
      Result := 'Setup couldn''t remove everything that the install that didn''t finish left in ' + Folder + '. Delete that folder yourself, or give another folder. Nothing was run.';
      exit;
    end;
  end;
  if not ForceDirectories(Folder) or not SaveStringToFile(AddBackslash(Folder) + UnfinishedMark, 'The setup of F.E.A.R. Access began installing F.E.A.R. into this folder on ' + GetDateTimeString('yyyy-mm-dd', '-', ':') + ', by running GOG''s setup. This file is taken out again once the game is whole. While it is here, that install did not finish, and what is in this folder is not a whole game. Run the setup of F.E.A.R. Access again to remove it and start over, or delete this folder.' + #13#10, False) then
  begin
    Result := 'Setup couldn''t write into the folder ' + Folder + '. Nothing was run.';
    exit;
  end;

  HelperStatus := ExpandConstant('{tmp}\game_status.txt');
  HelperStop := ExpandConstant('{tmp}\game_stop');
  DeleteFile(HelperStatus);
  DeleteFile(HelperStop);
  GogLog := ExtractFilePath(ExpandConstant('{log}'));
  if GogLog = '' then
    GogLog := AddBackslash(GetTempDir());
  GogLog := GogLog + 'FEAR Access Setup - log of the game setup ' + GetDateTimeString('yyyy-mm-dd hhnnss', '-', ':') + '.txt';
  StopQuestion := 'Stop installing the game?' + LineBreaks + 'Yes stops GOG''s setup and removes what it has copied so far. No lets it go on.';
  Log('Running GOG''s setup ' + Gog.Path + ' (' + Gog.Name + ') unseen, into ' + Folder + '. Its own log goes to ' + GogLog);
  if not Exec(Helper(), 'run /STATUS="' + HelperStatus + '" /STOP="' + HelperStop + '" /PARENT=' + IntToStr(ProcessId()) + ' /WATCH="' + Folder + '" /EXPECT=' + IntToStr(Gog.GameBytes) + ' /LOG="' + GogLog + '" -- "' + Gog.Path + '" /VERYSILENT /SP- /SUPPRESSMSGBOXES /NORESTART /NOCANCEL /LANG=english /DIR="' + Folder + '" /LOG="' + GogLog + '"', ExpandConstant('{tmp}'), SW_HIDE, ewNoWait, Code) then
  begin
    Result := 'Setup couldn''t start its helper program: ' + SysErrorMessage(Code) + ' Nothing was run.';
    RemoveGame(Folder, WasThere);
    exit;
  end;
  State := Follow(InstallingFiles, Lines);
  ExitCode := StrToIntDef(Value(Lines, 'exit'), -1);
  Copied := StrToInt64Def(Value(Lines, 'bytes'), 0);
  Log('GOG''s setup ended as: ' + State + ', exit code ' + Value(Lines, 'exit') + ', ' + Value(Lines, 'bytes') + ' bytes in ' + Folder + ' after ' + Value(Lines, 'elapsed') + ' seconds. ' + Value(Lines, 'error'));
  if Value(Lines, 'temporary_removed') <> '' then
    Log('The helper removed ' + Value(Lines, 'temporary_removed') + ' temporary folders of GOG''s setup and left ' + Value(Lines, 'temporary_left') + '. ' + Value(Lines, 'left'));

  // A stop is only asked for unseen (by a silent run, or by the question about a setup that seems stuck); the Stop button never leads here with the game's files all copied.
  Remove := False;
  if ((State = 'done') and (ExitCode = 0)) or ((State = 'stopped') and StopLate) then
  begin
    Missing := NewGameFault(Folder);
    if (Missing = '') and Gog.Known and (Copied < Gog.GameBytes) then
      Missing := 'the game''s files in ' + Folder + ' have ' + IntToStr(Copied) + ' bytes and should have ' + IntToStr(Gog.GameBytes);
    if Missing = '' then
    begin
      DeleteFile(AddBackslash(Folder) + UnfinishedMark);
      GameInstalledNow := True;
      if State = 'stopped' then
      begin
        LateNote := 'GOG''s setup was ended before its last steps were done, so the game''s shortcuts or DirectX 9 may be missing.';
        Log('The game''s files are in ' + Folder + '. ' + LateNote);
      end
      else
        Log('The game is installed in ' + Folder + '.');
      exit;
    end;
    if State = 'done' then
      Result := 'GOG''s setup ended without reporting an error, but the game isn''t whole: ' + Missing + '.'
    else
      Result := 'GOG''s setup was ended at its last steps, and the game isn''t whole: ' + Missing + '.';
  end
  else if State = 'done' then
    Result := 'GOG''s setup ended with an error (its exit code was ' + IntToStr(ExitCode) + '), so the game was not installed.'
  else if State = 'stopped' then
  begin
    Result := 'The install of the game was stopped.';
    Remove := True;
  end
  else if State = 'failed_to_start' then
  begin
    Result := 'GOG''s setup couldn''t be started: ' + Value(Lines, 'error') + '.';
    Remove := True;
  end
  else
  begin
    // Whatever became of the helper, anything it started must not go on unseen.
    SaveStringToFile(HelperStop, 'stop', False);
    WaitAwake(3000);
    Result := 'Setup lost touch with its helper program, so it can''t tell whether the game was installed.';
  end;
  LogTail(GogLog);

  // The folder was empty or not there when this began, so all that is in it now is from this run.
  if not Remove then
    Remove := SuppressibleMsgBox(Result + LineBreaks + 'What GOG''s setup copied is still in ' + Folder + ', and it is not a whole game. Remove it?' + LineBreaks + 'Yes removes it. No leaves it there.', mbConfirmation, MB_YESNO, IDYES) = IDYES;
  if Remove then
  begin
    RemoveGame(Folder, WasThere);
    if DirExists(Folder) and not (WasThere and FolderEmpty(Folder)) then
      Left := ' Some of what it copied could not be removed and is still in ' + Folder + '.'
    else
      Left := ' What it had copied was removed.';
  end
  else
    Left := ' What it had copied is still in ' + Folder + '.';
  Log(Result + Left);
  Result := Result + Left + ' GOG''s setup wrote down what it did in ' + GogLog + '.';
end;

// Installs the game: everything is looked at once more (time has passed since the pages), then GOG's files are read through, then GOG's setup runs. Empty if the game is installed.
function InstallTheGame(const Folder: String): String;
var
  Path: String;
begin
  Path := Gog.Path;
  if Path = '' then
  begin
    Result := 'Setup has no setup file of GOG''s to install the game from.';
    exit;
  end;
  LookAtGogSetup(Path, Gog);
  Result := Gog.Fault;
  if Result = '' then
    Result := NewGameFolderFault(Folder, Gog, ReadyTight);
  if Result = '' then
    if CheckForMutexes(GogSetupMutex) then
      Result := 'GOG''s setup for F.E.A.R. is already running on this computer. Let it finish or close it, then try again.';
  if Result <> '' then
  begin
    Result := Result + ' Nothing was run.';
    exit;
  end;

  ShowWork('Getting ready.', '');
  WorkNote.Caption := '';
  StopButton.Caption := '&Stop';
  WorkPage.SetProgress(0, 100);
  WorkPage.Show;
  try
    if not WizardSilent then
    try
      WizardForm.ActiveControl := StopButton;
    except
      Log('The Stop button couldn''t be given the focus: ' + GetExceptionMessage);
    end;
    Result := ReadGogFiles();
    if Result = '' then
      Result := RunGogSetup(Folder);
  finally
    WorkPage.Hide;
    WizardForm.Caption := PlainCaption;
  end;
end;

// The newest build. Setup asks for two small files, the description of the newest build and its signature. A description that isn't signed with the project's key is never believed, and what it names is only run if its SHA-256 is the one the description gives. The address and the key are built in, and no switch changes them in a real setup. Whatever goes wrong, setup goes on with the build it carries.

// Where newer builds are looked for, with the slash at its end; empty if this setup doesn't look. A setup that was itself just fetched doesn't, and /NOUPDATE says not to.
function NewestAddress(): String;
begin
#ifdef TestSetup
  Result := ExpandConstant('{param:TESTURL|}');
#else
  Result := NewestAt;
#endif
  if HasSwitch('NOUPDATE') or WasFetched() then
    Result := '';
end;

function FetchedPath(const Name: String): String;
begin
  Result := ExpandConstant('{tmp}\') + FetchedFolder + '\' + Name;
end;

function NewestName(): String;
begin
  Result := Newest.Version + ' (build ' + IntToStr(Newest.Number) + ', commit ' + Newest.Commit + ', ' + Newest.Date + ')';
end;

// The words of an error, made to stand inside a sentence: one line, with no full stop at its end.
function InPassing(const Fault: String): String;
begin
  Result := Fault;
  // What asks GitHub puts its own name in front of its errors.
  StringChangeEx(Result, 'WinHttp.WinHttpRequest: ', '', True);
  StringChangeEx(Result, #13#10, ' ', True);
  StringChangeEx(Result, #10, ' ', True);
  Result := Trim(Result);
  while (Length(Result) > 0) and (Copy(Result, Length(Result), 1) = '.') do
    Result := Trim(Copy(Result, 1, Length(Result) - 1));
end;

// Fetches a small text file into Path and waits that many seconds at most. Returns what went wrong, or nothing. Inno Setup's own download isn't used here because it has no time limit to set: a server that takes the call and then says nothing holds it for a minute.
function FetchText(const Address, Path: String; Seconds: Integer): String;
var
  Request: Variant;
  Text: String;
begin
  Result := '';
  try
    Request := CreateOleObject('WinHttp.WinHttpRequest.5.1');
    Request.Open('GET', Address, True);
    Request.Send();
    if not Request.WaitForResponse(Seconds) then
    begin
      Request.Abort();
      Result := 'no answer within ' + IntToStr(AskSeconds) + ' seconds';
    end
    else if Request.Status <> 200 then
      Result := 'it answered with status ' + IntToStr(Request.Status)
    else
    begin
      Text := Request.ResponseText;
      if not SaveStringToFile(Path, AnsiString(Text), False) then
        Result := 'its answer couldn''t be written to ' + Path;
    end;
  except
    Result := GetExceptionMessage;
  end;
end;

// Asks which build is the newest. True if it is newer than the one this setup carries, and then Newest says which it is. UpdateWords has what came of it in every case but one: nothing is said when nothing was asked.
function AskForNewest(): Boolean;
var
  Address, Path, Fault: String;
  Lines, Nothing: TArrayOfString;
  Start: Int64;
  Left, Order: Integer;
begin
  Result := False;
  if WasFetched() then
    UpdateWords := 'This is the newest build. Setup fetched it from GitHub just now.';
  Address := NewestAddress();
  if Address = '' then
    exit;

  Path := ExpandConstant('{tmp}\') + NewestFile;
  Start := TickCount();
  Fault := FetchText(Address + NewestFile, Path, AskSeconds);
  if Fault = '' then
  begin
    Left := AskSeconds - (TickCount() - Start) div 1000;
    if (Left < 1) or (Left > AskSeconds) then
      Left := 1;
    Fault := FetchText(Address + NewestFile + '.issig', Path + '.issig', Left);
  end;
  if Fault <> '' then
  begin
    UpdateWords := 'Setup couldn''t ask GitHub for a newer build (' + InPassing(Fault) + '), so it goes on with the one it carries.';
    Log(UpdateWords);
    exit;
  end;

  Lines := Nothing;
  try
    ISSigVerify(nil, Path, True, False);
    LoadStringsFromFile(Path, Lines);
    Newest.Version := Value(Lines, 'version');
    Newest.Number := StrToIntDef(Value(Lines, 'build'), 0);
    Newest.Commit := Value(Lines, 'commit');
    Newest.Date := Value(Lines, 'date');
    Newest.Size := StrToInt64Def(Value(Lines, 'size'), 0);
    Newest.Sha256 := Value(Lines, 'sha256');
    if (Newest.Version = '') or (Newest.Number <= 0) or (Length(Newest.Sha256) <> 64) then
      Fault := 'it doesn''t say which build it is';
  except
    Fault := 'it isn''t signed as this project signs its builds: ' + GetExceptionMessage;
  end;
  if Fault <> '' then
  begin
    UpdateWords := 'Setup asked GitHub for a newer build and can''t use the answer (' + InPassing(Fault) + '), so it goes on with the one it carries.';
    Log(UpdateWords);
    exit;
  end;

  Order := AgainstThis(Newest.Version, Newest.Number);
  Result := Order > 0;
  if Order > 0 then
    UpdateWords := 'GitHub has a newer build, ' + NewestName() + '.'
  else if Order = 0 then
    UpdateWords := 'This is the newest build. Setup asked GitHub just now.'
  else
    UpdateWords := 'This setup carries a newer build than the newest on GitHub, which is ' + NewestName() + '.';
  Log(UpdateWords);
end;

// The switches a fetched setup is started with: all that this one was given, but for those about asking for a newer build. Its log can't go into the same file, so it gets a file of its own beside it.
function PassedOn(): String;
var
  Index: Integer;
  Switch, Name: String;
begin
  Result := '';
  for Index := 1 to ParamCount do
  begin
    Switch := ParamStr(Index);
    Name := Uppercase(Switch);
    if (Name = '/NOUPDATE') or (Name = '/LOG') or (Pos('/ORIGIN=', Name) = 1) or (Pos('/TESTURL=', Name) = 1) then
      continue;
    if Pos('/LOG=', Name) = 1 then
      Switch := ChangeFileExt(Switch, '') + '_fetched' + ExtractFileExt(Switch);
    Result := Result + ' "' + Switch + '"';
  end;
  Result := Trim(Result + ' "/ORIGIN=' + ExpandConstant('{src}') + '"');
end;

// While a fetched setup runs, this one's window would only be in the way. It goes once the new one has said that it is up, and not before, so that no other program's window comes to the front in between.
procedure HideOnceUp(Window, Message, Timer, Time: Longword);
begin
  if UpSeen then
  begin
    KillTimer(0, UpTimer);
    WizardForm.Hide;
  end
  else
    UpSeen := FileExists(FetchedPath(UpMark));
end;

// Starts the fetched setup, waits until it is done, and ends this one with its exit code. It only comes back when the fetched setup couldn't be started, and then says why.
function HandOver(): String;
var
  Folder, Game: String;
  Lines: TArrayOfString;
  Code, Started: Integer;
begin
  Folder := GetCurrentDir();
  if not DirExists(Folder) then
    Folder := '';
  Log('Handing over to ' + FetchedPath(NewestSetup) + ' with: ' + PassedOn());
  if not WizardSilent and not IsUninstaller then
  begin
    AllowSetForegroundWindow($FFFFFFFF);
    if WizardForm <> nil then
      UpTimer := SetTimer(0, 0, 200, CreateCallback(@HideOnceUp));
  end;
  if not Exec(FetchedPath(NewestSetup), PassedOn(), Folder, SW_SHOWNORMAL, ewWaitUntilTerminated, Code) then
  begin
    if UpTimer <> 0 then
      KillTimer(0, UpTimer);
    Result := 'it couldn''t be started: ' + SysErrorMessage(Code);
    exit;
  end;
  Log('The fetched setup ended with exit code ' + IntToStr(Code) + '.');

  // The player asked the fetched setup to start the game, and it left that to this one (NextButtonClick says why).
  if LoadStringsFromFile(FetchedPath(StartMark), Lines) then
    if GetArrayLength(Lines) > 0 then
    begin
      Game := AddBackslash(Lines[0]) + 'FEAR.exe';
      if not ExecAsOriginalUser(Game, '', Lines[0], SW_SHOWNORMAL, ewNoWait, Started) then
        Log('The game couldn''t be started: ' + SysErrorMessage(Started));
    end;

  // Ending the ordinary way from here would lose the exit code, so what setup would tidy up itself is tidied up first.
  DelTree(ExpandConstant('{tmp}'), True, True, True);
  ExitProcess(Code);
end;

// The newest setup couldn't be fetched or started, so this one goes on with what it carries.
procedure NotFetched(const Fault: String);
begin
  UpdateWords := 'GitHub has a newer build, ' + NewestName() + ', but Setup couldn''t fetch it (' + InPassing(Fault) + '), so it goes on with the one it carries.';
  Log(UpdateWords);
end;

// Fetches the newest setup without a window, for silent runs and /CHECK, and hands over to it.
procedure FetchUnseen();
var
  Fault: String;
begin
  try
    DownloadTemporaryFile(NewestAddress() + NewestSetup, FetchedFolder + '\' + NewestSetup, Newest.Sha256, nil);
    Fault := HandOver();
  except
    Fault := GetExceptionMessage;
  end;
  NotFetched(Fault);
end;

// The same with someone at the wizard: its window opens early, on a page that shows how far the fetching is and has a button to stop it.
procedure FetchInWindow();
var
  Page: TDownloadWizardPage;
  Fault: String;
begin
  Page := CreateDownloadPage('A newer build', 'GitHub has {#AppName} ' + NewestName() + ', which is newer than the one in this file. Setup is fetching it.', nil);
  Page.ShowBaseNameInsteadOfUrl := True;
  Page.Clear;
  Page.Add(NewestAddress() + NewestSetup, FetchedFolder + '\' + NewestSetup, Newest.Sha256);
  Page.Show;
  WizardForm.Visible := True;
  Fault := '';
  try
    WizardForm.ActiveControl := Page.AbortButton;
  except
    Log('The Stop button couldn''t be given the focus: ' + GetExceptionMessage);
  end;
  try
    Page.Download;
  except
    if Page.AbortedByUser then
      Fault := 'it was stopped'
    else
      Fault := GetExceptionMessage;
  end;
  if Fault = '' then
  begin
    Page.SetText('The newest setup is here. Its window opens in a moment.', '');
    Fault := HandOver();
  end;
  Page.SetProgress(0, 0);
  Page.Hide;
  NotFetched(Fault);
end;

// A dry run, for tools\test_installer.py and for anyone who wants to know before installing: with /CHECK=<file> on the command line, setup writes into that file what it sees and would do, and ends there without showing or changing anything. The first line is the game folder it would offer (or the one given with /DIR), the second what is wrong with it or "ok". The lines after that are "key=value": the build this setup carries, the folder it was started from, what would happen to a mod already there, what came of asking GitHub for a newer build, and the setup file of GOG's it found (or was given with /GOGSETUP) with what it makes of it. The file is UTF-8 with a byte order mark.
function InitializeSetup(): Boolean;
var
  Target, Folder, Fault, SetupFile, Version, Commit, Date: String;
  Number, Count: Integer;
  SameBuild: Boolean;
  Seen: TGogSetup;
  Lines: TArrayOfString;
begin
  Result := True;
  Target := ExpandConstant('{param:CHECK|}');
  if AskForNewest() then
    if WizardSilent or (Target <> '') then
      FetchUnseen()
    else
      FetchWanted := True;
  if Target = '' then
    exit;
  Result := False;
  Folder := ExpandConstant('{param:DIR|}');
  if Folder = '' then
    Folder := FoundGameFolder();
  if Folder = '' then
    Fault := 'F.E.A.R. was not found: GOG''s setup has recorded no folder for it, and it isn''t in ' + UsualFolder + '.'
  else
  begin
    Fault := FolderFault(Folder);
    if Fault = '' then
      if GameRunning() then
        Fault := 'F.E.A.R. is running.';
    if Fault = '' then
      Fault := WriteFault(Folder);
  end;
  if Fault = '' then
    Fault := 'ok';

  // One line each, whatever line breaks the words for the player have in them.
  StringChangeEx(Fault, #13#10 + #13#10, ' ', True);
  StringChangeEx(Fault, #13#10, ' ', True);
  SetArrayLength(Lines, 17);
  Lines[0] := Folder;
  Lines[1] := Fault;
  Lines[2] := 'setup={#ModVersion} build {#BuildNumber} commit {#BuildCommit} {#BuildDate}';
  Lines[3] := 'source=' + SetupFolder();
  Lines[4] := 'mod_installed=';
  if ModIn(Folder, Version, Commit, Date, Number, SameBuild) then
  begin
    Lines[4] := 'mod_installed=' + Trim(Version + ' ' + Commit);
    if Trim(Version + Commit) = '' then
      Lines[4] := 'mod_installed=a build whose version can''t be read';
    if SameBuild then
      Lines[4] := Lines[4] + ' (this same build)';
  end;
  Lines[5] := 'mod_plan=';
  if Lines[1] = 'ok' then
    Lines[5] := 'mod_plan=' + ModPlan(Folder);
  Lines[6] := 'update=not asked';
  if UpdateWords <> '' then
    Lines[6] := 'update=' + UpdateWords;
  Count := 7;
  SetupFile := Unquoted(ExpandConstant('{param:GOGSETUP|}'));
  if SetupFile = '' then
    SetupFile := FindGogSetup();
  Lines[Count] := 'gog_setup=' + SetupFile;
  Count := Count + 1;
  Seen.Fault := 'none';
  if SetupFile <> '' then
  begin
    LookAtGogSetup(SetupFile, Seen);
    if Seen.Fault = '' then
      Lines[Count] := 'gog_setup_state=ok'
    else
      Lines[Count] := 'gog_setup_state=' + Seen.Fault;
    Lines[Count + 1] := 'gog_setup_is=' + Seen.Name;
    Lines[Count + 2] := 'gog_signer=' + Seen.Signer;
    Lines[Count + 3] := 'gog_data=' + IntToStr(Seen.Parts) + ' files, ' + IntToStr(Seen.DataBytes) + ' bytes';
    Lines[Count + 4] := 'gog_game_bytes=' + IntToStr(Seen.GameBytes);
    Lines[Count + 5] := 'gog_cloud_bytes=' + IntToStr(Seen.FetchBytes);
    Count := Count + 6;
  end;
  if Lines[1] = 'ok' then
    Lines[Count] := 'would=install the mod into the game it found'
  else if HasGame(Folder) then
    Lines[Count] := 'would=refuse this folder'
  else if Seen.Fault = '' then
    Lines[Count] := 'would=offer to install the game from GOG''s setup, then the mod (a silent run does that with /INSTALLGAME)'
  else
    Lines[Count] := 'would=ask for the game''s folder or for GOG''s setup file';
  SetArrayLength(Lines, Count + 1);
  SaveStringsToUTF8File(Target, Lines, False);
end;

procedure BrowseForGogSetup(Sender: TObject);
var
  Name, Start: String;
begin
  Name := Unquoted(OfferFile.Text);
  Start := ExtractFileDir(Name);
  if (Start = '') or not DirExists(Start) then
    Start := SetupFolder();
  if GetOpenFileName('GOG''s setup file for F.E.A.R.', Name, Start, 'GOG''s setup (setup_*.exe)|setup_*.exe|Programs (*.exe)|*.exe', 'exe') then
    OfferFile.Text := Name;
end;

// The page that is shown when no game was found: install it from GOG's setup, or say where it is. The choices themselves carry what matters, since a screen reader reads the control with the focus first.
procedure CreateOfferPage(const Found: String);
var
  FileLabel: TNewStaticText;
  Browse: TNewButton;
begin
  OfferPage := CreateCustomPage(wpInfoBefore, 'F.E.A.R. was not found', 'Setup can install the game for you, or you can say where it is.');
  OfferIntro := TNewStaticText.Create(OfferPage);
  OfferIntro.Parent := OfferPage.Surface;
  OfferIntro.AutoSize := False;
  OfferIntro.WordWrap := True;
  OfferIntro.SetBounds(0, 0, OfferPage.SurfaceWidth, ScaleY(92));
  if Found = '' then
    OfferIntro.Caption := 'Setup did not find F.E.A.R. on this computer, and found no setup file of GOG''s for it near itself. If you have GOG''s setup files for the game (from your GOG account: one .exe and its .bin files, all in one folder), give the .exe below.'
  else if Gog.Fault <> '' then
    OfferIntro.Caption := 'Setup did not find F.E.A.R. on this computer. It found ' + Found + ', but can''t use it: ' + Gog.Fault
  else
    OfferIntro.Caption := 'Setup did not find F.E.A.R. on this computer. It found GOG''s setup for the game, ' + Found + ' (' + Gog.Name + ', with ' + Roomy(Gog.DataBytes) + ' of data files). Setup can run it for you. GOG''s own windows stay hidden, and this window shows how far it is.';

  OfferInstall := TNewRadioButton.Create(OfferPage);
  OfferInstall.Parent := OfferPage.Surface;
  OfferInstall.Caption := '&Install F.E.A.R. from GOG''s setup files, then {#AppName}';
  OfferInstall.SetBounds(0, ScaleY(98), OfferPage.SurfaceWidth, ScaleY(20));
  OfferHave := TNewRadioButton.Create(OfferPage);
  OfferHave.Parent := OfferPage.Surface;
  OfferHave.Caption := 'The game is &already installed. I will give its folder.';
  OfferHave.SetBounds(0, ScaleY(120), OfferPage.SurfaceWidth, ScaleY(20));

  FileLabel := TNewStaticText.Create(OfferPage);
  FileLabel.Parent := OfferPage.Surface;
  FileLabel.Caption := 'GOG''s &setup file for the game (its name starts with setup_f.e.a.r and ends in .exe):';
  FileLabel.SetBounds(0, ScaleY(152), OfferPage.SurfaceWidth, ScaleY(16));
  OfferFile := TNewEdit.Create(OfferPage);
  OfferFile.Parent := OfferPage.Surface;
  OfferFile.SetBounds(0, ScaleY(170), OfferPage.SurfaceWidth - ScaleX(96), ScaleY(23));
  OfferFile.Text := Found;
  FileLabel.FocusControl := OfferFile;
  Browse := TNewButton.Create(OfferPage);
  Browse.Parent := OfferPage.Surface;
  Browse.Caption := 'B&rowse...';
  Browse.SetBounds(OfferPage.SurfaceWidth - ScaleX(88), ScaleY(169), ScaleX(88), ScaleY(25));
  Browse.OnClick := @BrowseForGogSetup;

  // Controls made here end up in Windows' list of the page's controls in the reverse of the order they were made in. A screen reader takes a box's name from the text just before it in that list, and reads a page in the list's order, so the list is turned round: each control goes behind the ones made before it.
  OfferIntro.SendToBack;
  OfferInstall.SendToBack;
  OfferHave.SendToBack;
  FileLabel.SendToBack;
  OfferFile.SendToBack;
  Browse.SendToBack;

  // A silent run installs the game only when it is told to. With someone at the wizard, installing is offered first when there is something to install from.
  if WizardSilent then
    OfferInstall.Checked := HasSwitch('INSTALLGAME')
  else
    OfferInstall.Checked := (Found <> '') and (Gog.Fault = '');
  OfferHave.Checked := not OfferInstall.Checked;
end;

procedure InitializeWizard();
var
  Found, Words: String;
begin
  if FetchWanted then
    FetchInWindow();
  PlainCaption := WizardForm.Caption;
  PlainDiskSpace := WizardForm.DiskSpaceLabel.Caption;

  // A folder remembered from an earlier run that no longer holds the game gives way to the one found now. A folder given on the command line is never replaced: a wrong one there must fail, not land in another copy of the game.
  if ExpandConstant('{param:DIR|}') = '' then
    if not HasGame(WizardDirValue) then
      if FoundGameFolder() <> '' then
        WizardForm.DirEdit.Text := FoundGameFolder();
  OfferNeeded := not HasGame(WizardDirValue);

  Found := '';
  Gog.Path := '';
  Gog.Fault := '';
  if OfferNeeded then
  begin
    Found := Unquoted(ExpandConstant('{param:GOGSETUP|}'));
    if Found = '' then
      Found := FindGogSetup();
    if Found <> '' then
      LookAtGogSetup(Found, Gog);
  end;
  CreateOfferPage(Found);

  WorkPage := CreateOutputProgressPage('Installing F.E.A.R.', 'GOG''s setup installs the game with its own windows hidden. This page shows how far it is.');
  WorkNote := TNewStaticText.Create(WorkPage);
  WorkNote.Parent := WorkPage.Surface;
  WorkNote.AutoSize := False;
  WorkNote.WordWrap := True;
  WorkNote.SetBounds(0, WorkPage.ProgressBar.Top + WorkPage.ProgressBar.Height + ScaleY(12), WorkPage.SurfaceWidth, ScaleY(78));
  StopButton := TNewButton.Create(WorkPage);
  StopButton.Parent := WorkPage.Surface;
  StopButton.Caption := '&Stop';
  StopButton.SetBounds(0, WorkNote.Top + WorkNote.Height + ScaleY(8), WorkPage.SurfaceWidth, WizardForm.NextButton.Height);
  StopButton.OnClick := @StopChosen;

  // The same turning round as on the page that offers the install, so that the page reads from its first line down to the Stop button.
  WorkPage.Msg1Label.SendToBack;
  WorkPage.Msg2Label.SendToBack;
  WorkPage.ProgressBar.SendToBack;
  WorkNote.SendToBack;
  StopButton.SendToBack;

  Words := '';
  if UpdateWords <> '' then
    Words := LineBreaks + UpdateWords;
  if OfferNeeded then
    WizardForm.WelcomeLabel2.Caption := 'This puts {#AppName} {#ModVersion} into F.E.A.R.' + Words + LineBreaks + 'Setup did not find the game on this computer. It can install the game for you from GOG''s setup files, or you can say where the game is.'
  else
    WizardForm.WelcomeLabel2.Caption := 'This puts {#AppName} {#ModVersion} into your copy of F.E.A.R. in ' + WizardDirValue + '.' + LineBreaks + ModPlan(WizardDirValue) + Words + LineBreaks + 'Close the game before you go on.';
end;

// Whether the shortcut file is there and starts the FEAR.exe in Folder.
function ShortcutTo(const Shortcut, Folder: String): Boolean;
var
  Shell, Link: Variant;
  Target: String;
begin
  Result := False;
  if not FileExists(Shortcut) then
    exit;
  try
    Shell := CreateOleObject('WScript.Shell');
    Link := Shell.CreateShortcut(Shortcut);
    Target := Link.TargetPath;
    Result := CompareText(Target, AddBackslash(Folder) + 'FEAR.exe') = 0;
  except
    Log('The shortcut ' + Shortcut + ' couldn''t be read: ' + GetExceptionMessage);
  end;
end;

// How to start a game that GOG's setup has just installed into Folder, from what is really there: GOG's setup makes its shortcuts in its last steps, and nothing else proves it did. The names are the ones its install made in November 2026.
function HowToStart(const Folder: String): String;
var
  Menu, Desktop: Boolean;
begin
  Menu := ShortcutTo(ExpandConstant('{commonprograms}\F.E.A.R. Platinum Collection [GOG.com]\F.E.A.R. Platinum Collection.lnk'), Folder);
  Desktop := ShortcutTo(ExpandConstant('{commondesktop}\F.E.A.R. Platinum Collection.lnk'), Folder);
  Log('Shortcuts of GOG''s that start the game in ' + Folder + ': in the Start menu ' + IntToStr(Ord(Menu)) + ', on the desktop ' + IntToStr(Ord(Desktop)) + '.');
  if Menu and Desktop then
    Result := 'GOG''s setup put the game in the Start menu and on the desktop as F.E.A.R. Platinum Collection.'
  else if Menu then
    Result := 'GOG''s setup put the game in the Start menu as F.E.A.R. Platinum Collection.'
  else if Desktop then
    Result := 'GOG''s setup put the game on the desktop as F.E.A.R. Platinum Collection.'
  else
    Result := 'Start the game with FEAR.exe in that folder.';
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  // The page that fetches a newer build comes up before this one is made.
  if OfferPage <> nil then
    if PageID = OfferPage.ID then
      Result := not OfferNeeded;
end;

procedure CurPageChanged(CurPageID: Integer);
var
  Taller: Integer;
begin
  if CurPageID = wpWelcome then
  begin
    // The setup that fetched this one hides its own window now.
    if WasFetched() then
      SaveStringToFile(ExpandConstant('{src}\') + UpMark, 'up', False);
  end
  else if CurPageID = wpSelectDir then
  begin
    WizardForm.DiskSpaceLabel.Caption := PlainDiskSpace;
    if InstallingGame and not GameInstalledNow then
    begin
      WizardForm.PageNameLabel.Caption := 'The game''s new folder';
      WizardForm.PageDescriptionLabel.Caption := 'Where should F.E.A.R. be installed?';
      WizardForm.SelectDirLabel.Caption := 'Setup will install F.E.A.R. into the folder below, then put {#AppName} into it. The folder must be empty or new.';
      WizardForm.DiskSpaceLabel.Caption := 'The game takes ' + Roomy(Gog.GameBytes) + ', and GOG''s setup needs more room than that while it works.';
    end
    else if not HasGame(WizardDirValue) then
      WizardForm.SelectDirLabel.Caption := 'There is no F.E.A.R. in the folder below. Give the game''s folder, or choose Back to have Setup install the game.'
    else
      WizardForm.SelectDirLabel.Caption := '{#AppName} goes into the folder F.E.A.R. is installed in. Setup found the game in the folder below.';
  end
  else if CurPageID = wpReady then
  begin
    // The page's own line under its heading speaks of "your copy of F.E.A.R.", which isn't there yet.
    if InstallingGame and not GameInstalledNow then
      WizardForm.PageDescriptionLabel.Caption := 'Setup is ready to install F.E.A.R., and then put {#AppName} into it.';
  end
  else if CurPageID = wpFinished then
  begin
    if GameInstalledNow then
    begin
      if LateNote <> '' then
        WizardForm.FinishedLabel.Caption := 'F.E.A.R. is in ' + WizardDirValue + ', with {#AppName} in it. ' + LateNote + ' Start the game with FEAR.exe in that folder. While you play, F1 opens the mod''s help.' + LineBreaks + 'Choose Finish to close Setup.'
      else
        WizardForm.FinishedLabel.Caption := 'F.E.A.R. is installed in ' + WizardDirValue + ', with {#AppName} in it. ' + HowToStart(WizardDirValue) + ' While you play, F1 opens the mod''s help.' + LineBreaks + 'Choose Finish to close Setup.';
      Taller := WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
      WizardForm.RunList.Top := WizardForm.RunList.Top + Taller;
      WizardForm.RunList.Height := WizardForm.RunList.Height - Taller;
    end;
  end;
end;

// What the Ready page lists before anything is done.
function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  if InstallingGame and not GameInstalledNow then
  begin
    Result := 'First, the game:' + NewLine;
    if Unfinished(WizardDirValue) then
      Result := Result + Space + 'What an install that didn''t finish left in ' + WizardDirValue + ' is removed.' + NewLine;
    if Gog.FetchBytes > 0 then
      Result := Result + Space + 'GOG''s setup files are in a cloud folder. ' + Roomy(Gog.FetchBytes) + ' of them are brought onto this computer.' + NewLine;
    if Gog.Known then
      Result := Result + Space + 'GOG''s setup files are checked: ' + Roomy(Gog.DataBytes) + ' to read.' + NewLine;
    Result := Result + Space + 'GOG''s setup, ' + Gog.Path + ', installs F.E.A.R.' + NewLine;
    Result := Result + Space + 'It goes into ' + WizardDirValue + NewLine;
    Result := Result + Space + 'It takes ' + Roomy(Gog.GameBytes) + ' and a good while to copy. GOG''s own windows stay hidden.' + NewLine;
    if ReadyTight <> '' then
      Result := Result + Space + ReadyTight + NewLine;
    Result := Result + NewLine + 'Then the mod:' + NewLine + Space + '{#AppName} {#ModVersion} (build {#BuildNumber}) is put into the game.';
  end
  else
    Result := MemoDirInfo + NewLine + NewLine + 'The mod:' + NewLine + Space + ModPlan(WizardDirValue);
end;

function LeftToTheFirst(): Boolean; forward;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Fault, Path: String;
begin
  Result := True;
  Fault := '';
  if CurPageID = wpFinished then
  begin
    // The box that starts the game: a fetched setup leaves that to the one that fetched it.
    if WizardForm.RunList.Items.Count > 0 then
      if WizardForm.RunList.Checked[0] then
        if LeftToTheFirst() then
          WizardForm.RunList.Checked[0] := False;
  end
  else if CurPageID = OfferPage.ID then
  begin
    InstallingGame := OfferInstall.Checked;
    if InstallingGame then
    begin
      Path := Unquoted(OfferFile.Text);
      if Path = '' then
        Fault := 'Give GOG''s setup file for the game first: type where it is into the box, or choose Browse. Its name starts with setup_f.e.a.r and ends in .exe.'
      else
      begin
        LookAtGogSetup(Path, Gog);
        Fault := Gog.Fault;
        if Fault <> '' then
          Fault := Fault + LineBreaks + 'Nothing was run.';
      end;
    end;
  end
  else if CurPageID = wpSelectDir then
  begin
    if InstallingGame and not GameInstalledNow then
      Fault := NewGameFolderFault(WizardDirValue, Gog, ReadyTight)
    else
      Fault := FolderFault(WizardDirValue);
  end
  else if CurPageID = wpReady then
  begin
    if not InstallingGame or GameInstalledNow then
    begin
      Result := WaitForGameClosed('Setup can''t change its files');
      if not Result then
        Log('The game is running and was not closed, so nothing was installed.');
    end;
  end;
  if Fault <> '' then
  begin
    Log('Refused: ' + Fault);
    SuppressibleMsgBox(Fault, mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

// The last look before any of the mod's files is touched, and, when the game is to be installed first, the place where that happens. A fault here stops the install with its words on the wizard's page.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Folder: String;
begin
  Folder := ExpandConstant('{app}');
  Result := '';
  if InstallingGame and not GameInstalledNow then
    Result := InstallTheGame(Folder);
  if Result = '' then
    Result := FolderFault(Folder);
  if Result = '' then
    if GameRunning() then
      Result := 'F.E.A.R. is running, and Setup can''t change its files while it runs. Close the game, then choose Back and Install again.';
  if Result = '' then
    Result := WriteFault(Folder);
  if Result <> '' then
    Log('Not installing: ' + Result);
end;

procedure Report(const Text: String);
begin
  Log(Text);
  SuppressibleMsgBox(Text, mbError, MB_OK, IDOK);
end;

procedure KeepOriginal(const Path: String);
begin
  if not FileExists(Path + '.orig') then
    if FileCopy(Path, Path + '.orig', True) then
      Log('Kept the game''s own ' + ExtractFileName(Path) + ' as ' + ExtractFileName(Path) + '.orig.');
end;

// Default.archcfg gets a line of its own naming the mod's folder, after the game's archives. The game's own list ends without a line break, so one goes in first and the last archive keeps its name.
procedure NameSoundFolder(const Folder: String);
var
  Path: String;
  Data, LineBreak: AnsiString;
begin
  Path := AddBackslash(Folder) + 'Default.archcfg';
  LineBreak := Bytes(#13#10);
  if not LoadStringFromFile(Path, Data) then
  begin
    Report('Setup couldn''t read Default.archcfg in ' + Folder + ', so the game won''t find the mod''s sounds. The mod says so when you play.');
    exit;
  end;
  if HasTreeLine(Data) then
  begin
    Log('Default.archcfg already names the sound folder.');
    exit;
  end;
  KeepOriginal(Path);
  if Length(Data) > 0 then
    if ByteAt(Data, Length(Data)) <> 10 then
      Data := Data + LineBreak;
  Data := Data + Bytes(TreeLine) + LineBreak;
  if SaveStringToFile(Path, Data, False) then
    Log('Default.archcfg now names ' + TreeLine + '.')
  else
    Report('Setup couldn''t write Default.archcfg in ' + Folder + ', so the game won''t find the mod''s sounds. The mod says so when you play.');
end;

// dxwrapper.ini gets LoadPlugins = 1. Only the value changes; the rest of the line and the file stay as they were.
procedure LoadPluginsOn(const Folder: String);
var
  Path: String;
  Data: AnsiString;
  Equals, Last: Integer;
begin
  Path := AddBackslash(Folder) + 'dxwrapper.ini';
  if not LoadStringFromFile(Path, Data) then
  begin
    Report('Setup couldn''t read dxwrapper.ini in ' + Folder + ', so the game may not load the mod.');
    exit;
  end;
  if not FindSetting(Data, 'loadplugins', Equals, Last) then
  begin
    Report('dxwrapper.ini in ' + Folder + ' has no LoadPlugins line, so the game may not load the mod.');
    exit;
  end;
  if SpanIs(Data, Equals + 1, Last, '1') then
  begin
    Log('dxwrapper.ini loads plugins.');
    exit;
  end;
  KeepOriginal(Path);
  Data := Copy(Data, 1, Equals - 1) + Bytes('= 1') + Copy(Data, Last + 1, Length(Data) - Last);
  if SaveStringToFile(Path, Data, False) then
    Log('dxwrapper.ini now loads plugins (LoadPlugins = 1).')
  else
    Report('Setup couldn''t write dxwrapper.ini in ' + Folder + ', so the game won''t load the mod.');
end;

// Setup starts the game as the player, without the administrator's rights it has itself. A fetched setup can't do that: the setup that started it had those rights already. So it leaves the game to that one, which can (HandOver). True if the word was left.
function LeftToTheFirst(): Boolean;
var
  Game: TArrayOfString;
begin
  Result := False;
  if not WasFetched() then
    exit;
  SetArrayLength(Game, 1);
  Game[0] := WizardDirValue;
  Result := SaveStringsToUTF8File(ExpandConstant('{src}\') + StartMark, Game, False);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Folder, OldCues: String;
begin
#ifdef TestSetup
  // A silent run has no last page with a box to tick, so a test asks for the game with a switch.
  if (CurStep = ssDone) and HasSwitch('TESTSTART') then
    LeftToTheFirst();
#endif
  if CurStep <> ssPostInstall then
    exit;
  Folder := ExpandConstant('{app}');

  // Before build 0.0.17 the plugin played its cues itself, from scripts\fear_access_sounds; the game plays them now, from the folder Default.archcfg names.
  OldCues := AddBackslash(Folder) + 'scripts\fear_access_sounds';
  if DirExists(OldCues) then
    if DelTree(OldCues, True, True, True) then
      Log('Removed the old scripts\fear_access_sounds folder, which nothing uses any more.');
  NameSoundFolder(Folder);
  LoadPluginsOn(Folder);

  if GameInstalledNow then
  begin
    // What GOG's setup wrote down stays with the game, beside the mod's own logs.
    if (GogLog <> '') and FileExists(GogLog) then
      FileCopy(GogLog, AddBackslash(Folder) + 'scripts\fear_access_game_install.log', False);

    // The game needs this file of DirectX 9. GOG's setup installs DirectX unless an earlier GOG game is on record as having done so.
    if not FileExists(ExpandConstant('{syswow64}\d3dx9_27.dll')) then
      Report('The game is installed, but Windows has no d3dx9_27.dll, a file of DirectX 9 that F.E.A.R. needs to start. GOG''s setup should have installed it. Installing the DirectX 9 runtime from Microsoft (search for "DirectX End-User Runtimes June 2010") puts it there.');
  end;
end;

// If setup ends while the helper is still at work (an error, or Windows closing it), the helper is told to stop, so that nothing goes on installing with no window to show it. The helper also stops by itself when setup is gone.
procedure DeinitializeSetup();
var
  Lines: TArrayOfString;
  Waited: Integer;
begin
  if not HelperRunning or (HelperStop = '') then
    exit;
  SaveStringToFile(HelperStop, 'stop', False);
  for Waited := 1 to 200 do
  begin
    if LoadStringsFromFile(HelperStatus, Lines) then
      if (Value(Lines, 'state') <> 'running') and (Value(Lines, 'state') <> '') then
        break;
    Sleep(100);
  end;
end;

// Uninstalling: the line comes out of Default.archcfg before the folder it names is removed. If what is left is the game's own file (as kept in .orig, with or without the line break setup added), the kept copy goes back byte for byte and the copy is removed.
procedure UnnameSoundFolder(const Folder: String);
var
  Path: String;
  Data, Rest, Original, LineBreak: AnsiString;
  Removed: Integer;
begin
  Path := AddBackslash(Folder) + 'Default.archcfg';
  LineBreak := Bytes(#13#10);
  if not LoadStringFromFile(Path, Data) then
  begin
    Log('Default.archcfg could not be read, so it is left as it is.');
    exit;
  end;
  Rest := WithoutTreeLine(Data, Removed);
  if Removed = 0 then
  begin
    Log('Default.archcfg has no line for the mod.');
    exit;
  end;
  if LoadStringFromFile(Path + '.orig', Original) then
    if (Rest = Original) or (Rest = Original + LineBreak) then
    begin
      if SaveStringToFile(Path, Original, False) then
      begin
        DeleteFile(Path + '.orig');
        Log('Default.archcfg is the game''s own again, byte for byte.');
      end
      else
        Log('Default.archcfg could not be written.');
      exit;
    end;
  if SaveStringToFile(Path, Rest, False) then
    Log('Took the mod''s line out of Default.archcfg. Other changes in it were kept.')
  else
    Log('Default.archcfg could not be written.');
end;

function InitializeUninstall(): Boolean;
begin
  Result := WaitForGameClosed('the mod can''t be removed');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    UnnameSoundFolder(ExpandConstant('{app}'));
end;
