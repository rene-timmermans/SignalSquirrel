; SPDX-License-Identifier: GPL-3.0-or-later
; Inno Setup script for the Windows installer, run by scripts/windows-package.sh:
;   iscc /DAppVersion=<version> /DAppFiles=<stage\bin> /DOutputDir=<dist> packaging\windows\signalsquirrel.iss
; Installs per user by default (no administrator rights needed); the first page
; offers "for all users" as well.
#ifndef AppVersion
  #error AppVersion is required
#endif
#ifndef AppFiles
  #error AppFiles is required
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist\windows"
#endif

[Setup]
AppId={{3B7E5C21-9D4A-4F0E-8A61-2C5D7F9E4B13}
AppName=SignalSquirrel
AppVersion={#AppVersion}
AppVerName=SignalSquirrel {#AppVersion}
AppPublisher=Infodatek
AppPublisherURL=https://github.com/rene-timmermans/SignalSquirrel
AppSupportURL=https://github.com/rene-timmermans/SignalSquirrel/issues
AppUpdatesURL=https://github.com/rene-timmermans/SignalSquirrel/releases/latest
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\SignalSquirrel
DefaultGroupName=SignalSquirrel
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
LicenseFile=..\..\LICENSE
SetupIconFile=..\..\icons\signalsquirrel.ico
UninstallDisplayIcon={app}\signalsquirrel.exe
UninstallDisplayName=SignalSquirrel
OutputDir={#OutputDir}
OutputBaseFilename=signalsquirrel-{#AppVersion}-windows-x64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes
CloseApplications=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "nl"; MessagesFile: "compiler:Languages\Dutch.isl"

[CustomMessages]
en.SurveyFile=SignalSquirrel site survey
nl.SurveyFile=SignalSquirrel-meting
en.OpenLocationSettings=Open the location settings (needed to see Wi-Fi networks)
nl.OpenLocationSettings=Locatie-instellingen openen (nodig om Wi-Fi-netwerken te zien)

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; An update replaces the program files completely, so no stale DLL or plugin
; of an older version stays behind.
Type: filesandordirs; Name: "{app}\*"

[Files]
Source: "{#AppFiles}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\SignalSquirrel"; Filename: "{app}\signalsquirrel.exe"; AppUserModelID: "Infodatek.SignalSquirrel"
Name: "{autodesktop}\SignalSquirrel"; Filename: "{app}\signalsquirrel.exe"; AppUserModelID: "Infodatek.SignalSquirrel"; Tasks: desktopicon

[Registry]
; .ssq is SignalSquirrel's own format: open it with a double click.
Root: HKA; Subkey: "Software\Classes\.ssq"; ValueType: string; ValueData: "SignalSquirrel.Survey"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.ssq\OpenWithProgids"; ValueType: string; ValueName: "SignalSquirrel.Survey"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\SignalSquirrel.Survey"; ValueType: string; ValueData: "{cm:SurveyFile}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\SignalSquirrel.Survey\DefaultIcon"; ValueType: string; ValueData: """{app}\signalsquirrel.exe"",0"
Root: HKA; Subkey: "Software\Classes\SignalSquirrel.Survey\shell\open\command"; ValueType: string; ValueData: """{app}\signalsquirrel.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Applications\signalsquirrel.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "SignalSquirrel"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\signalsquirrel.exe\SupportedTypes"; ValueType: string; ValueName: ".ssq"; ValueData: ""

[Run]
Filename: "ms-settings:privacy-location"; Description: "{cm:OpenLocationSettings}"; Flags: shellexec nowait postinstall skipifsilent unchecked
Filename: "{app}\signalsquirrel.exe"; Description: "{cm:LaunchProgram,SignalSquirrel}"; Flags: nowait postinstall skipifsilent
