; wavRely Assemblage DAC 3.1 Platinum - Windows installer (Inno Setup 6).
;
; Build from the repository root:
;   iscc /DAppVersion=1.0.1 /DSourceDir=<folder with VST3, Standalone, docs> installer\windows.iss

#ifndef AppVersion
  #define AppVersion "1.0.1"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\AssemblageDAC31-Windows-x64"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif
#define Product "wavRely Assemblage DAC 3.1 Platinum"

[Setup]
; Never change AppId: Windows uses it to recognise upgrades.
AppId={{7C0B6E0D-6A55-4C1E-9B0F-3D31A7D4E231}
AppName={#Product}
AppVersion={#AppVersion}
AppVerName={#Product} {#AppVersion}
AppPublisher=wavRely
VersionInfoVersion={#AppVersion}
VersionInfoCompany=wavRely
VersionInfoDescription={#Product} Setup
DefaultDirName={autopf}\wavRely\Assemblage DAC 3.1 Platinum
DisableProgramGroupPage=yes
DisableDirPage=yes
PrivilegesRequired=admin
MinVersion=10.0
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
UninstallDisplayName={#Product}
OutputDir={#OutputDir}
OutputBaseFilename=wavRely-Assemblage-DAC-3.1-Platinum-{#AppVersion}-Windows-x64-Setup

[Types]
Name: "plugin"; Description: "VST3 plugin only"
Name: "full"; Description: "VST3 plugin and standalone app (live input only)"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plugin (64-bit)"; Types: full plugin custom; Flags: fixed
Name: "standalone"; Description: "Standalone app"; Types: full

[Files]
Source: "{#SourceDir}\VST3\{#Product}.vst3\*"; DestDir: "{commoncf64}\VST3\{#Product}.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourceDir}\Standalone\{#Product}.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "{#SourceDir}\*.md"; DestDir: "{app}\Documentation"; Flags: ignoreversion
Source: "{#SourceDir}\libhdcd-LICENSE.txt"; DestDir: "{app}\Documentation"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#Product}"; Filename: "{app}\{#Product}.exe"; Components: standalone
