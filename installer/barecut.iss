; BareCut installer. Build with scripts\build-installer.ps1, which packages dist\BareCut first.
#define AppName "BareCut"
#define AppVersion "0.1.0"
#define Dist "..\dist\BareCut"

[Setup]
AppId={{6F1C2B7A-4D3E-4B8A-9C61-2E5B0D7A9F14}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=José Victor
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=BareCut-{#AppVersion}-setup
SetupIconFile=..\resources\barecut.ico
UninstallDisplayIcon={app}\barecut.exe
UninstallDisplayName={#AppName}
Compression=lzma2/ultra64
SolidCompression=yes
ChangesAssociations=yes
WizardStyle=modern dark
WizardBackColor=#1A1B1D
WizardImageFile=images\side1x.bmp,images\side2x.bmp
WizardSmallImageFile=images\small1x.bmp,images\small2x.bmp

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "assoc"; Description: "Open .bcut projects with {#AppName}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#Dist}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\barecut.exe"
Name: "{group}\{cm:UninstallProgram,{#AppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\barecut.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.bcut"; ValueType: string; ValueName: ""; ValueData: "BareCut.Project"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\BareCut.Project"; ValueType: string; ValueName: ""; ValueData: "BareCut project"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\BareCut.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\barecut.exe,0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\BareCut.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\barecut.exe"" ""%1"""; Tasks: assoc

[Run]
Filename: "{app}\barecut.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
