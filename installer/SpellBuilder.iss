; Inno Setup script: Windows installer for Spell Builder
[Setup]
AppName=Spell Builder
AppVersion=1.0.0
AppPublisher=Alien Audio
DefaultDirName={autopf}\Spell Builder
DisableProgramGroupPage=yes
DisableDirPage=yes
OutputDir=..
OutputBaseFilename=SpellBuilder-Windows-Setup
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
Compression=lzma
SolidCompression=yes

[Files]
Source: "..\dist\Spell Builder.vst3\*"; DestDir: "{commoncf64}\VST3\Spell Builder.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
