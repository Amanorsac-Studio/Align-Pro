; Inno Setup script for AlignPro (Windows x64).
; ISCC.exe /DAppVersion=<version from CMakeLists.txt> /DBuildDir=<..\build\x> installer\AlignPro.iss
#ifndef AppVersion
  #error Pass /DAppVersion=x.y.z (the project version in CMakeLists.txt)
#endif
#ifndef BuildDir
  #define BuildDir "..\build\ara"
#endif
#define Art BuildDir + "\plugin\AlignPro_artefacts\Release"
#define Vst3Dir "{commoncf64}\VST3"

[Setup]
AppId={{6B0D3E52-91C7-4E0A-8F5B-3C7A1D94E2B8}
AppName=AlignPro
AppVersion={#AppVersion}
AppVerName=AlignPro {#AppVersion}
AppPublisher=Amanorsac Studio
AppPublisherURL=https://amanorsac.studio
AppSupportURL=https://amanorsac.studio/legal
VersionInfoVersion={#AppVersion}
DefaultDirName={commonpf64}\Amanorsac Studio\AlignPro
DirExistsWarning=no
DisableProgramGroupPage=yes
DisableWelcomePage=no
OutputDir=..\dist
OutputBaseFilename=AlignPro-{#AppVersion}-Windows
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=AlignPro {#AppVersion}
CloseApplications=yes

[Messages]
WelcomeLabel1=[name/ver]
WelcomeLabel2=Multi-microphone time and phase alignment.%n%nClose the DAW before you continue.
FinishedLabelNoIcons=AlignPro is installed. Rescan plug-ins in the DAW.
FinishedLabel=AlignPro is installed. Rescan plug-ins in the DAW.

[Types]
Name: "full"; Description: "Full installation"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-in with ARA ({#Vst3Dir}\AlignPro.vst3)"; Types: full custom
Name: "standalone"; Description: "Standalone application and command line tool"; Types: full

[InstallDelete]
; never mix files of an older bundle with the new one
Type: filesandordirs; Name: "{#Vst3Dir}\AlignPro.vst3"; Components: vst3

[Files]
Source: "{#Art}\VST3\AlignPro.vst3\*"; DestDir: "{#Vst3Dir}\AlignPro.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Art}\Standalone\AlignPro.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "{#BuildDir}\tools\aligncli\aligncli.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "README-INSTALL.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{commonprograms}\AlignPro"; Filename: "{app}\AlignPro.exe"; Components: standalone

[UninstallDelete]
Type: filesandordirs; Name: "{#Vst3Dir}\AlignPro.vst3"
