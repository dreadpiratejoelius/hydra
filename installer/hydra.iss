; Per-user installer: no administrator rights. Built by installer/package.ps1.
[Setup]
AppId={{6E0B1D0C-5B0B-4C53-9B5E-7A4C1F0E2D31}
AppName=Hydra
AppVersion={#Version}
AppPublisher=Hydra
DefaultDirName={autopf}\Hydra
DefaultGroupName=Hydra
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
AppMutex=Local\HydraLauncher
UninstallDisplayIcon={app}\hydra.exe
WizardStyle=modern
Compression=lzma2
OutputDir={#Out}
OutputBaseFilename=HydraSetup-{#Version}

[Tasks]
Name: desktopicon; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#Bin}\hydra.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "THIRD-PARTY-NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\Hydra"; Filename: "{app}\hydra.exe"
Name: "{autodesktop}\Hydra"; Filename: "{app}\hydra.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\hydra.exe"; Description: "Open Hydra"; Flags: nowait postinstall skipifsilent
; Hydra's own Update button installs silently and asks for this.
Filename: "{app}\hydra.exe"; Flags: nowait; Check: Relaunch

[Code]
function Relaunch: Boolean;
begin
  Result := WizardSilent and (ExpandConstant('{param:RELAUNCH|0}') = '1');
end;
