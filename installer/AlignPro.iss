; Inno Setup script for AlignPro (Windows x64). Follows 06_AMANORSAC_INSTALLER_AND_PACKAGING_STANDARD
; (requirement numbers in brackets).
; ISCC.exe /DAppVersion=<version in CMakeLists.txt> [/DBuildDir=..\build] installer\AlignPro.iss
#ifndef AppVersion
  #error Pass /DAppVersion=x.y.z (the project version in CMakeLists.txt)
#endif
#ifndef BuildDir
  #define BuildDir "..\build\ara"
#endif
; Overridden only to test the script without administrator rights.
#ifndef Vst3Dir
  #define Vst3Dir "{commoncf64}\VST3"
#endif
#ifndef Privileges
  #define Privileges "admin"
#endif
#define Art BuildDir + "\plugin\AlignPro_artefacts\Release"
; Ninja writes aligncli.exe to the target folder, Visual Studio to a Release subfolder.
#define Cli BuildDir + "\tools\aligncli\aligncli.exe"
#if !FileExists(AddBackslash(SourcePath) + Cli)
  #define Cli BuildDir + "\tools\aligncli\Release\aligncli.exe"
#endif

[Setup]
AppId={{6B0D3E52-91C7-4E0A-8F5B-3C7A1D94E2B8}
AppName=AlignPro
AppVersion={#AppVersion}
AppVerName=AlignPro {#AppVersion}
AppPublisher=Amanorsac Studio
AppPublisherURL=https://amanorsac.studio
AppSupportURL=https://amanorsac.studio/legal
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\Amanorsac Studio\AlignPro
DisableDirPage=no
DirExistsWarning=no
DisableProgramGroupPage=yes
DisableWelcomePage=no
OutputDir=..\dist
OutputBaseFilename=AlignPro-{#AppVersion}-Windows
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired={#Privileges}
WizardStyle=modern
WizardSizePercent=120
SetupIconFile=art\icon.ico
WizardImageFile=art\wizard-large.bmp
WizardSmallImageFile=art\wizard-small.bmp
LicenseFile=LICENCE.txt
UninstallDisplayName=AlignPro {#AppVersion}
UninstallDisplayIcon={app}\icon.ico
CloseApplications=yes

[Messages]
WelcomeLabel1=[name/ver]
WelcomeLabel2=Aligns the time, polarity and phase of the microphones on one source.%n%nClose the DAW before you continue.%n%nAmanorsac Studio - amanorsac.studio

[Types]
Name: "full"; Description: "Full installation"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
; [P11, P12] {app} cannot be shown here: it is set on the next page and listed on the Ready page.
Name: "vst3"; Description: "VST3 plug-in with ARA - {#Vst3Dir}\AlignPro.vst3"; Types: full custom
Name: "standalone"; Description: "Standalone application and command line tool - folder set on the next page"; Types: full

[InstallDelete]
; Never mix files of an older bundle with the new one.
Type: filesandordirs; Name: "{#Vst3Dir}\AlignPro.vst3"; Components: vst3

[Files]
Source: "{#Art}\VST3\AlignPro.vst3\*"; DestDir: "{#Vst3Dir}\AlignPro.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
; [P14] optional second copy
Source: "{#Art}\VST3\AlignPro.vst3\*"; DestDir: "{code:GetExtraDir}\AlignPro.vst3"; Components: vst3; Check: HasExtraDir; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Art}\Standalone\AlignPro.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "{#Cli}"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "README.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "art\icon.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\AlignPro"; Filename: "{app}\AlignPro.exe"; IconFilename: "{app}\icon.ico"; Components: standalone

[UninstallDelete]
Type: filesandordirs; Name: "{#Vst3Dir}\AlignPro.vst3"

[Code]
var
  ExtraPage: TInputQueryWizardPage;

procedure BrowseExtra(Sender: TObject);
var
  Dir: String;
begin
  Dir := ExtraPage.Values[0];
  if BrowseForFolder('Select the additional plug-in folder.', Dir, True) then
    ExtraPage.Values[0] := Dir;
end;

{ [P14] Not CreateInputDirPage: that page rejects an empty folder, and empty is the default here. }
procedure InitializeWizard;
var
  Browse: TNewButton;
begin
  ExtraPage := CreateInputQueryPage(wpSelectComponents, 'Additional plug-in folder',
    'Optional second copy of the VST3 plug-in',
    'The plug-in is always installed in the standard folder that DAWs scan. To also copy it ' +
    'to another folder, enter that folder here. Otherwise leave this empty.');
  ExtraPage.Add('Additional folder (optional):', False);
  ExtraPage.Values[0] := ExpandConstant('{param:EXTRADIR|}');
  Browse := TNewButton.Create(ExtraPage);
  Browse.Parent := ExtraPage.Surface;
  Browse.Caption := 'Browse...';
  Browse.SetBounds(0, ExtraPage.Edits[0].Top + ExtraPage.Edits[0].Height + ScaleY(8), ScaleX(88), ScaleY(25));
  Browse.OnClick := @BrowseExtra;
end;

function GetExtraDir(Param: String): String;
begin
  Result := RemoveBackslashUnlessRoot(Trim(ExtraPage.Values[0]));
end;

function HasExtraDir: Boolean;
begin
  Result := GetExtraDir('') <> '';
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = ExtraPage.ID) and not WizardIsComponentSelected('vst3');
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpSelectComponents) and not WizardIsComponentSelected('vst3')
     and not WizardIsComponentSelected('standalone') then
  begin
    SuppressibleMsgBox('Select at least one component.', mbError, MB_OK, IDOK);
    Result := False;
  end;
  if (CurPageID = ExtraPage.ID) and HasExtraDir and (ExtractFileDrive(GetExtraDir('')) = '') then
  begin
    SuppressibleMsgBox('Enter a full path including the drive letter, or leave the field empty.', mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

function InstalledPaths: String;
begin
  Result := '';
  if WizardIsComponentSelected('vst3') then
  begin
    Result := Result + ExpandConstant('{#Vst3Dir}\AlignPro.vst3') + #13#10;
    if HasExtraDir then
      Result := Result + AddBackslash(GetExtraDir('')) + 'AlignPro.vst3' + #13#10;
  end;
  if WizardIsComponentSelected('standalone') then
    Result := Result + ExpandConstant('{app}\AlignPro.exe') + #13#10 + ExpandConstant('{app}\aligncli.exe') + #13#10;
  Result := Result + ExpandConstant('{app}\README.txt');
end;

{ [P11] every destination in full before anything is written }
function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := 'Files to install:' + NewLine + InstalledPaths;
end;

{ [P15] the final page lists the installed paths as selectable text }
procedure CurPageChanged(CurPageID: Integer);
var
  Memo: TNewMemo;
begin
  if CurPageID <> wpFinished then
    Exit;
  WizardForm.FinishedLabel.AutoSize := False;
  WizardForm.FinishedLabel.Height := ScaleY(84);
  WizardForm.FinishedLabel.Caption := 'AlignPro {#AppVersion} is installed. Rescan plug-ins in the DAW, open AlignPro ' +
    'and enter the licence key from amanorsac.studio/my-apps.' + #13#10#13#10 + 'Installed files:';
  Memo := TNewMemo.Create(WizardForm);
  Memo.Parent := WizardForm.FinishedPage;
  Memo.SetBounds(WizardForm.FinishedLabel.Left, WizardForm.FinishedLabel.Top + ScaleY(92),
                 WizardForm.FinishedLabel.Width, ScaleY(110));
  Memo.ReadOnly := True;
  Memo.ScrollBars := ssVertical;
  Memo.Text := InstalledPaths;
end;
