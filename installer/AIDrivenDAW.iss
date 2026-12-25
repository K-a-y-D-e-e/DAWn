; Made by package.ps1, which passes the folder to install as App.

#define Name "AI Driven DAW"
#define Program "AIDrivenDAW.exe"

[Setup]
; Windows recognizes an update by this id. Never change it.
AppId={{4A204338-EE03-419F-B419-E5D1FC424DE4}
AppName={#Name}
AppVersion={#GetStringFileInfo(AddBackslash(App) + Program, "ProductVersion")}
AppPublisher=Kaydee
AppPublisherURL=https://github.com/K-a-y-D-e-e/DAWn
; For this user only, so no administrator rights are needed.
PrivilegesRequired=lowest
DefaultDirName={autopf}\{#Name}
; Not a choice, because an update deletes a folder below it.
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputBaseFilename=AI-Driven-DAW-Setup
UninstallDisplayIcon={app}\{#Program}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"

[InstallDelete]
; Packages of an older version would mix with the new ones.
Type: filesandordirs; Name: "{app}\ai_backend\python"

[Files]
Source: "{#App}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Program}"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#Program}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#Program}"; Description: "{cm:LaunchProgram,{#Name}}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; Python writes files here while it runs.
Type: filesandordirs; Name: "{app}\ai_backend\python"
Type: filesandordirs; Name: "{app}\ai_backend\__pycache__"
