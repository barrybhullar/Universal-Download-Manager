[Setup]
AppName=Universal Download Manager
AppVersion=2.2.9
AppPublisher=SirraDudes
AppPublisherURL=https://github.com/barrybhullar/Universal-Download-Manager
DefaultDirName={autopf}\Universal Download Manager
DefaultGroupName=Universal Download Manager
OutputDir=..\dist
OutputBaseFilename=UDM-Setup-x64
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
SetupIconFile=..\resources\udm.ico
UninstallDisplayIcon={app}\UDM.exe

[Files]
Source: "..\dist_stage\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Universal Download Manager"; Filename: "{app}\UDM.exe"
Name: "{autodesktop}\Universal Download Manager"; Filename: "{app}\UDM.exe"

[Run]
Filename: "{app}\UDM.exe"; Description: "Launch Universal Download Manager"; Flags: nowait postinstall skipifsilent
