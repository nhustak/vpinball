; Inno Setup 6 installer script for Visual Pinball X (BGFX x64) - nhustak/vpinball fork
; Built via make\package_win_bgfx.ps1 or directly with ISCC.exe.

#ifndef AppVersion
  #define AppVersion "10.9.0-dev"
#endif
#ifndef AppNumericVersion
  #define AppNumericVersion "10.9.0.0"
#endif
#ifndef RepoRoot
  #define RepoRoot "..\.."
#endif
#ifndef SourceDir
  #define SourceDir RepoRoot + "\.build\bin\vpx\Release_BGFX-x64"
#endif
#ifndef OutputDir
  #define OutputDir RepoRoot + "\.build\dist"
#endif
#ifndef OutputBaseFilename
  #define OutputBaseFilename "VPinballX-BGFX-" + AppVersion + "-win-x64-Setup"
#endif

[Setup]
AppId={{8E6F4B2A-9D31-4C5E-A7B8-3F1D2E9C6A40}
AppName=Visual Pinball X (BGFX)
AppVersion={#AppVersion}
AppVerName=Visual Pinball X (BGFX) {#AppVersion}
AppPublisher=nhustak (Visual Pinball fork)
AppPublisherURL=https://github.com/nhustak/vpinball
AppSupportURL=https://github.com/nhustak/vpinball/issues
AppUpdatesURL=https://github.com/nhustak/vpinball/releases
VersionInfoVersion={#AppNumericVersion}
VersionInfoProductName=Visual Pinball X (BGFX)
VersionInfoProductVersion={#AppNumericVersion}
VersionInfoDescription=Visual Pinball X (BGFX x64) Installer
DefaultDirName={autopf}\VPinballX
DefaultGroupName=Visual Pinball X (BGFX)
DisableDirPage=no
DisableProgramGroupPage=yes
UsePreviousAppDir=yes
UsePreviousGroup=yes
UsePreviousTasks=yes
; Non-admin per-user install by default (avoids UAC prompts); users can still choose all-users mode
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
CloseApplicationsFilter=VPinballX_BGFX64.exe
RestartApplications=yes
LicenseFile={#RepoRoot}\LICENSE
SetupIconFile={#RepoRoot}\src\ui\win\res\vpinball.ico
UninstallDisplayIcon={app}\VPinballX_BGFX64.exe
UninstallDisplayName=Visual Pinball X (BGFX) {#AppVersion}
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; Never ship or overwrite user configs (VPinballX.ini), logs, or compiler intermediates.
; Inno Setup only uninstalls files it installed, so user tables, ROMs, configs, and scripts are preserved.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "VPinballX.ini,*.log,*.pdb,*.exp,*.lib,*.ilk,*.iobj,*.ipdb"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Visual Pinball X (BGFX)"; Filename: "{app}\VPinballX_BGFX64.exe"; WorkingDir: "{app}"; Comment: "Visual Pinball X (BGFX) v{#AppVersion}"
Name: "{group}\{cm:UninstallProgram,Visual Pinball X (BGFX)}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Visual Pinball X (BGFX)"; Filename: "{app}\VPinballX_BGFX64.exe"; WorkingDir: "{app}"; Comment: "Visual Pinball X (BGFX) v{#AppVersion}"; Tasks: desktopicon

[Run]
Filename: "{app}\VPinballX_BGFX64.exe"; Description: "{cm:LaunchProgram,Visual Pinball X (BGFX)}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\VPinballX_BGFX64.exe"; Flags: nowait skipifnotsilent; Check: ShouldRelaunchAfterSilentInstall

[Code]
function ShouldRelaunchAfterSilentInstall: Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;
