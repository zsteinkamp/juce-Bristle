; Inno Setup script: installs Bristle.vst3 into the standard
; C:\Program Files\Common Files\VST3 folder.
;   iscc /DAppVersion=1.0 installer\windows\Bristle.iss

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif

[Setup]
AppId={{5A598886-D363-4032-A3D9-78C42D2F9F8C}
AppName=Bristle
AppVersion={#AppVersion}
AppPublisher=Zack Steinkamp
AppPublisherURL=https://github.com/zsteinkamp/juce-Bristle
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=no
UsePreviousAppDir=no
; Keep the uninstaller out of the VST3 folder so DAW scanners don't trip on it.
UninstallFilesDir={commonpf64}\Zack Steinkamp\Bristle
UninstallDisplayName=Bristle (VST3)
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
OutputDir=..\..\dist
OutputBaseFilename=Bristle-{#AppVersion}-Windows-Setup

[Files]
Source: "..\..\build\Bristle_artefacts\Release\VST3\Bristle.vst3\*"; DestDir: "{commoncf64}\VST3\Bristle.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Bristle.vst3"

[Messages]
FinishedLabel=Bristle has been installed into C:\Program Files\Common Files\VST3.%n%nRescan plug-ins in your DAW; it's listed under Zack Steinkamp.
