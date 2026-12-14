; Hotkey Detective Plus - Inno Setup 6 Installer Script
; Based on ITachiLab/hotkey-detective (GPL-3.0). Licensed under GPL-3.0.

#ifndef MyAppVersion
  #define MyAppVersion "2.0.0"
#endif

#define MyAppName "Hotkey Detective Plus"
#define MyAppPublisher "Hotkey Detective Plus (Based on ITachiLab/hotkey-detective)"
#define MyAppURL "https://github.com/Serendipity-Xan/hotkey-detective"
#define MyAppExeName "HotkeyDetectivePlus.exe"

[Setup]
AppId={{8C6B74E2-5D91-4B8F-9C3A-7E4F2A1D6B90}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases
AppMutex=Local\HkdPlus_SingleInstance_v1
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
LicenseFile=..\LICENSE
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
SetupIconFile=..\detective\res\main.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
OutputDir=..\dist
OutputBaseFilename=HotkeyDetectivePlus-v{#MyAppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
VersionInfoVersion={#MyAppVersion}.0
VersionInfoDescription={#MyAppName} Setup
VersionInfoCopyright=Copyright (C) 2021 Krzysztof "Itachi" Bak; Modified 2026 Hotkey Detective Plus (GPL-3.0)

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut / 创建桌面快捷方式"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\dist\HotkeyDetectivePlus.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\hkd_helper_x86.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\hkd_hook_x64.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\hkd_hook_x86.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{autoprograms}\{#MyAppName}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName} / 立即启动 {#MyAppName}"; Flags: nowait postinstall skipifsilent
