; Inno Setup script: builds PromptSampler-Setup.exe (run by GitHub Actions).
; Installs the VST3 plugin where Studio One and other hosts look for it.

#define AppName "PromptSampler"
#ifndef AppVersion
  #define AppVersion "0.2.0"
#endif

[Setup]
AppId={{6C1B7F3E-4D2A-4E8B-9F51-2A7C5D3E9B10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=PromptSampler
DefaultDirName={commoncf64}\VST3\PromptSampler.vst3
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=PromptSampler-Setup
Compression=lzma2
SolidCompression=yes
UninstallDisplayName={#AppName} (VST3)
WizardStyle=modern

[Files]
; The whole .vst3 bundle folder produced by the build
Source: "..\plugin\build\PromptSampler_artefacts\Release\VST3\PromptSampler.vst3\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Messages]
FinishedLabel=PromptSampler is installed.%n%nIn Studio One: Options > Locations > VST Plug-Ins > Scan (or restart Studio One), then add PromptSampler as an instrument and click Settings to paste your API keys.
