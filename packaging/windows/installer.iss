; Build: ISCC /DStage=<payload dir> /DVersion=<x.y.z> /O<out dir> installer.iss
[Setup]
AppId={{6F1C2B9E-3B6A-4E57-9D2C-8A1F4C7E5B31}
AppName=Hammond B3 Organ
AppVersion={#Version}
AppPublisher=Hammond B3 Organ project
DefaultDirName={autopf}\Hammond B3 Organ
DefaultGroupName=Hammond B3 Organ
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=HammondB3-{#Version}-windows-x64-setup
Compression=lzma2
SolidCompression=yes

[Files]
Source: "{#Stage}\HammondB3.vst3\*"; DestDir: "{commoncf64}\VST3\HammondB3.vst3"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#Stage}\hammond_b3_studio.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\docs\*"; DestDir: "{app}\docs"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{group}\Hammond B3 Studio"; Filename: "{app}\hammond_b3_studio.exe"
Name: "{group}\Manual"; Filename: "{app}\docs\MANUAL.md"

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\HammondB3.vst3"
