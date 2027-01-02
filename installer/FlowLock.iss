; FlowLock installer (Inno Setup 6). Same shape as the VYRON setup: one Setup.exe,
; Start Menu entry, optional desktop icon and start-with-Windows, clean uninstall.
#define AppName "FlowLock"
#define AppVersion "2.1.5"
#define AppPublisher "VYRON"
#define AppExe "FlowLock.exe"

; The shipped installer has no browser inside it, so it checks for one and says
; plainly where to get it. The workflow turns that on with /DBrowserCheck; the
; full offline installer, which carries the browser, is built without it.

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
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
; The user asked for the classic wizard shape: Welcome first, then the license.
; Modern style hides Welcome by default, so turn it back on.
DisableWelcomePage=no
; The licence page shows our MIT terms and every third-party notice we ship,
; including WinDivert's LGPLv3, because we redistribute its DLL and driver.
LicenseFile=..\THIRD-PARTY-NOTICES.txt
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
; restartreplace is the last resort for a file still in use: Windows replaces it
; on the next boot instead of the setup dying on a DeleteFile code-5 dialog.
Source: "..\dist\FlowLock\FlowLock.exe"; DestDir: "{app}"; Flags: ignoreversion restartreplace
Source: "..\dist\FlowLock\WinDivert.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace
Source: "..\dist\FlowLock\WinDivert64.sys"; DestDir: "{app}"; Flags: ignoreversion restartreplace
Source: "..\dist\FlowLock\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\FlowLock\THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\FlowLock\README.md"; DestDir: "{app}"; Flags: ignoreversion
; The relay list the build fetched, so a first run on a blocked line still has
; countries to choose from. It is loaded as stale and refreshed on first use.
; The web UI travels beside the exe when this build made one. The ImGui build
; has no ui-web folder, so the line is skipped there and nothing changes.
Source: "..\dist\FlowLock\ui-web\*"; DestDir: "{app}\ui-web"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
; The browser the window uses travels with the app: WebView2 Fixed Version.
; A build without it (the ImGui build) simply has no such folder and the line
; is skipped.
Source: "..\dist\FlowLock\WebView2Runtime\*"; DestDir: "{app}\WebView2Runtime"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "..\dist\FlowLock\relays-seed.txt"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
; The bundled VPN client and its adapter driver, so the OpenVPN over TCP 443
; mode works on a machine with nothing else installed. The client is unmodified
; and its licence and written source offer ship beside it.
Source: "..\dist\FlowLock\openvpn\*"; DestDir: "{app}\openvpn"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
; The adapter driver and one adapter, set up the way the driver package itself
; expects: the signed package is registered with the driver store, then one
; adapter is created for FlowLock to bind to. Both steps are silent, and the
; uninstall removes the adapter again.
Filename: "{sys}\pnputil.exe"; Parameters: "/add-driver ""{app}\openvpn\driver\OemVista.inf"" /install"; Flags: runhidden waituntilterminated; StatusMsg: "Installing the VPN adapter driver..."; Check: FileExists(ExpandConstant('{app}\openvpn\driver\OemVista.inf'))
Filename: "{app}\openvpn\tapctl.exe"; Parameters: "create --name ""FlowLock VPN"""; Flags: runhidden waituntilterminated; Check: AdapterMissing
Filename: "{sys}\schtasks.exe"; Parameters: "/Create /TN ""FlowLock"" /TR ""\""{app}\{#AppExe}\"" --tray"" /SC ONLOGON /RL HIGHEST /F"; Flags: runhidden; Tasks: autostart
; FlowLock.exe carries requireAdministrator in its manifest. Post-install entries
; default to the original (non-elevated) user token, and CreateProcess from there
; to an exe that demands elevation fails with error 740. runascurrentuser launches
; it with Setup's own elevated token: no error dialog, no second UAC prompt.
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent runascurrentuser

[UninstallRun]
; The adapter goes with the app. The driver package itself stays in the driver
; store, which is what Windows expects of a signed driver, but no adapter is
; left behind for the user to wonder about.
Filename: "{app}\openvpn\tapctl.exe"; Parameters: "delete ""FlowLock VPN"""; Flags: runhidden waituntilterminated; RunOnceId: "FlowLockTap"; Check: FileExists(ExpandConstant('{app}\openvpn\tapctl.exe'))
Filename: "{sys}\schtasks.exe"; Parameters: "/Delete /TN ""FlowLock"" /F"; Flags: runhidden; RunOnceId: "FlowLockTask"
; Light mode leaves Windows Firewall rules and QoS policies behind if FlowLock
; was killed instead of closed. The uninstaller removes them the same way the
; app does on exit.
Filename: "{app}\{#AppExe}"; Parameters: "--purge-rules"; Flags: runhidden waituntilterminated; RunOnceId: "FlowLockPurge"

[Code]
#ifdef BrowserCheck
// This installer has no browser inside it, so it has to say, in plain words and
// before anything is written, whether this PC already has one. It is not an
// error and the install carries on either way: the only thing that changes is
// whether the person is offered the free Microsoft install first.
function WebView2Present: Boolean;
var
  Version: String;
begin
  // Edge's own record of the runtime, which is what every installer checks.
  Result :=
    RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Version)
    or RegQueryStringValue(HKCU, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Version)
    or RegQueryStringValue(HKLM, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Version);
  if (not Result) or (Version = '') or (Version = '0.0.0.0') then
    Result := FileExists(ExpandConstant('{pf32}\Microsoft\EdgeWebView\Application\msedgewebview2.exe'))
           or FileExists(ExpandConstant('{pf}\Microsoft\EdgeWebView\Application\msedgewebview2.exe'));
end;

procedure CheckBrowser;
var
  Answer: Integer;
begin
  if WebView2Present then exit;
  Answer := MsgBox(
    'FlowLock draws its window with Microsoft Edge WebView2, a free component from Microsoft that this PC ' +
    'does not have yet.' + #13#10#13#10 +
    'FlowLock installs and runs without it, but the window stays empty until it is there. It is a small ' +
    'download from Microsoft and takes a minute.' + #13#10#13#10 +
    'Open the Microsoft download page now?',
    mbConfirmation, MB_YESNO);
  if Answer = IDYES then
    ShellExec('open', 'https://go.microsoft.com/fwlink/p/?LinkId=2124703', '', '', SW_SHOWNORMAL, ewNoWait, Answer);
end;
#endif

// Release everything a previous install can hold: a running FlowLock (tray or
// foreground) keeps its files open, and the WinDivert kernel driver keeps
// WinDivert64.sys locked until the service is stopped. Deleting the service
// lets the driver unload; without this, installing over a used install failed
// with DeleteFile code 5 (access denied) on WinDivert64.sys.
// The WinDivert driver service is not ours to delete unless we created it:
// another program on the machine may be using the same driver, and stopping it
// under that program is not this installer's business. Ownership is recorded
// once, at the install that found no WinDivert service already running, and the
// record lives beside the app so an install-over keeps it.
#ifdef BrowserCheck
procedure InitializeWizard;
begin
  CheckBrowser;
end;
#endif

function DriverMarker: String;
begin
  Result := ExpandConstant('{app}\.flowlock-driver-owned');
end;

// Inno has no ServiceExists of its own; sc query answers the same question and
// returns non-zero when the service is not there.
function ServicePresent(Name: String): Boolean;
var
  ResultCode: Integer;
begin
  Result := Exec(ExpandConstant('{sys}\sc.exe'), 'query "' + Name + '"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode)
            and (ResultCode = 0);
end;

// Whether one named service is ours: its binary has to live in our folder. Read
// from the registry rather than parsed out of sc, so it cannot be fooled by a
// localised message and cannot match a path that merely contains our folder name.
function OwnsService(const Name: String): Boolean;
var
  Image, AppDir: String;
begin
  Result := False;
  if not RegQueryStringValue(HKLM, 'SYSTEM\CurrentControlSet\Services\' + Name, 'ImagePath', Image) then exit;
  AppDir := Lowercase(ExpandConstant('{app}'));
  if Pos(AppDir, Lowercase(Image)) > 0 then begin
    Log(Name + ' points inside the install folder; treating it as ours');
    Result := True;
  end;
end;

function OwnsDriver(): Boolean;
begin
  // The marker we write when we create it, or a service of that name whose
  // binary is in our folder. This is only used to decide whether to leave a
  // marker behind; stopping and deleting are decided per service below,
  // because "WinDivert1.4" is a name other products use as well and deleting
  // theirs would take another program's driver away.
  Result := FileExists(DriverMarker) or OwnsService('WinDivert') or OwnsService('WinDivert1.4');
end;

procedure NoteDriverOwnership();
begin
  if OwnsDriver() then begin
    if not FileExists(DriverMarker) then
      SaveStringToFile(DriverMarker, 'FlowLock created the WinDivert service on this machine.' + #13#10, False);
    exit;
  end;
  if ServicePresent('WinDivert') or ServicePresent('WinDivert1.4') then begin
    Log('WinDivert was already installed by something else; leaving it alone');
    exit;
  end;
  ForceDirectories(ExpandConstant('{app}'));
  SaveStringToFile(DriverMarker, 'FlowLock created the WinDivert service on this machine.' + #13#10, False);
  Log('WinDivert was not present; FlowLock owns the service it creates');
end;

// The VPN adapter is created once. Creating it again on an upgrade would leave
// a second "FlowLock VPN" adapter behind.
function AdapterMissing(): Boolean;
var
  ResultCode: Integer;
begin
  Result := True;
  if not FileExists(ExpandConstant('{app}\openvpn\tapctl.exe')) then begin
    Result := False;
    exit;
  end;
  if Exec(ExpandConstant('{sys}\netsh.exe'), 'interface show interface name="FlowLock VPN"', '',
          SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := ResultCode <> 0;
end;

procedure KillAppAndDriver;
var
  ResultCode: Integer;
  SysPath: String;
  I: Integer;
begin
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/f /im FlowLock.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  // Per service, not per product: each one is stopped and deleted only when its
  // own binary lives in our folder.
  if OwnsService('WinDivert') then begin
    Exec(ExpandConstant('{sys}\sc.exe'), 'stop WinDivert', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Exec(ExpandConstant('{sys}\sc.exe'), 'delete WinDivert', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end else
    Log('the WinDivert service is not FlowLock''s; not stopping or deleting it');
  if OwnsService('WinDivert1.4') then begin
    Exec(ExpandConstant('{sys}\sc.exe'), 'stop WinDivert1.4', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Exec(ExpandConstant('{sys}\sc.exe'), 'delete WinDivert1.4', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end else
    Log('the WinDivert1.4 service is not FlowLock''s; not stopping or deleting it');
  // The kernel can take a moment to unload the driver image; give the old
  // driver file a few seconds to become deletable. If it still will not go,
  // Inno's own extraction (restartreplace above) finishes the job on reboot.
  SysPath := ExpandConstant('{app}\WinDivert64.sys');
  if FileExists(SysPath) then
    for I := 1 to 20 do begin
      if DeleteFile(SysPath) then break;
      Sleep(300);
    end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    KillAppAndDriver;
end;

// Carry the installer's language choice into the app's first run: seed a
// minimal config.json with the matching lang value before the app starts.
// An existing config is never touched, so reinstalls keep the user's choice.
procedure CurStepChanged(CurStep: TSetupStep);
var
  Dir, Cfg, Lang: String;
begin
  if CurStep = ssInstall then
    KillAppAndDriver;
  if CurStep = ssPostInstall then begin
    NoteDriverOwnership();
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
; so nothing of FlowLock is left on the machine. The service's own copy of the
; rules lives in ProgramData and goes with it: the smoke test found that folder
; still there after an uninstall.
Type: filesandordirs; Name: "{userappdata}\FlowLock"
Type: filesandordirs; Name: "{commonappdata}\FlowLock"
