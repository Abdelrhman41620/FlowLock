; FlowLock installer (Inno Setup 6). Same shape as the VYRON setup: one Setup.exe,
; Start Menu entry, optional desktop icon and start-with-Windows, clean uninstall.
#define AppName "FlowLock"
#define AppVersion "1.1.0"
#define AppPublisher "Abdelrhman Mohamed"
#define AppExe "FlowLock.exe"

[Setup]
AppId={{6C2A9E44-5B71-4E3B-9A2C-1D7B3E5F8A10}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
OutputDir=..\dist\installer
OutputBaseFilename=FlowLock-Setup
SetupIconFile=..\assets\flowlock.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName} {#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; The user asked for the classic wizard shape: Welcome first, then the license.
; Modern style hides Welcome by default, so turn it back on.
DisableWelcomePage=no
LicenseFile=..\LICENSE
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
CloseApplications=no
AllowNoIcons=yes

[CustomMessages]
en.AutoStartTask=Start FlowLock with Windows (silent, in the tray)
ar.AutoStartTask=تشغيل FlowLock مع Windows (بصمت في منطقة الإعلامات)
en.StartupGroup=Startup:
ar.StartupGroup=بدء التشغيل:

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ar"; MessagesFile: "compiler:Languages\Arabic.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "autostart"; Description: "{cm:AutoStartTask}"; GroupDescription: "{cm:StartupGroup}"; Flags: unchecked

[Files]
Source: "..\dist\FlowLock\FlowLock.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\FlowLock\WinDivert.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\FlowLock\WinDivert64.sys"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\FlowLock\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\FlowLock\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{sys}\schtasks.exe"; Parameters: "/Create /TN ""FlowLock"" /TR ""\""{app}\{#AppExe}\"" --tray"" /SC ONLOGON /RL HIGHEST /F"; Flags: runhidden; Tasks: autostart
; FlowLock.exe carries requireAdministrator in its manifest. Post-install entries
; default to the original (non-elevated) user token, and CreateProcess from there
; to an exe that demands elevation fails with error 740. runascurrentuser launches
; it with Setup's own elevated token: no error dialog, no second UAC prompt.
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent runascurrentuser

[UninstallRun]
Filename: "{sys}\schtasks.exe"; Parameters: "/Delete /TN ""FlowLock"" /F"; Flags: runhidden; RunOnceId: "FlowLockTask"
; Light mode leaves Windows Firewall rules and QoS policies behind if FlowLock
; was killed instead of closed. The uninstaller removes them the same way the
; app does on exit.
Filename: "{app}\{#AppExe}"; Parameters: "--purge-rules"; Flags: runhidden waituntilterminated; RunOnceId: "FlowLockPurge"

[Code]
// Carry the installer's language choice into the app's first run: seed a
// minimal config.json with the matching lang value before the app starts.
// An existing config is never touched, so reinstalls keep the user's choice.
procedure CurStepChanged(CurStep: TSetupStep);
var
  Dir, Cfg, Lang: String;
begin
  if CurStep = ssPostInstall then begin
    Dir := ExpandConstant('{userappdata}\FlowLock');
    ForceDirectories(Dir);
    Cfg := Dir + '\config.json';
    if not FileExists(Cfg) then begin
      if ActiveLanguage = 'ar' then Lang := '1' else Lang := '0';
      SaveStringToFile(Cfg, '{"lang":' + Lang + '}', False);
    end;
  end;
end;

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
; Settings and logs live in the user's AppData. Uninstalling now takes them too,
; so nothing of FlowLock is left on the machine.
Type: filesandordirs; Name: "{userappdata}\FlowLock"
