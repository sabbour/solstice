#ifndef MyAppVersion
  #error "MyAppVersion must be defined"
#endif
#ifndef StageDir
  #error "StageDir must be defined"
#endif
#ifndef OutputDir
  #error "OutputDir must be defined"
#endif
#ifndef IconFile
  #error "IconFile must be defined"
#endif

[Setup]
AppId={{B7E4A6F2-8C3D-4E1A-9F2B-6D5C4E3A2B1F}
AppName=Solstice
AppVersion={#MyAppVersion}
AppVerName=Solstice {#MyAppVersion}
AppPublisher=Ahmed Sabbour
AppPublisherURL=https://github.com/sabbour/solstice
AppSupportURL=https://github.com/sabbour/solstice/issues
DefaultDirName={autopf}\Solstice
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Setup tells Explorer about the new .equatorpreset type when it ends.
ChangesAssociations=yes
DisableProgramGroupPage=yes
LicenseFile={#StageDir}\LICENSE
SetupIconFile={#IconFile}
UninstallDisplayIcon={app}\Solstice.exe
OutputDir={#OutputDir}
OutputBaseFilename=Solstice-{#MyAppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "installvst3"; Description: "Install the Solstice VST3 plug-in for all users"; Check: IsAdminInstallMode

[Files]
Source: "{#StageDir}\Solstice.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\solstice-setup-helper.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\solstice-crash-helper.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\onnxruntime.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\msvcp140.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\msvcp140_1.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\vcruntime140.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\vcruntime140_1.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\Solstice.vst3\*"; DestDir: "{commoncf64}\VST3\Solstice.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Tasks: installvst3; Check: IsAdminInstallMode
Source: "{#StageDir}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\prism\youtube-tools.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\note-model.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\muscriptor_worker.py"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\factory-match-model.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\factory-match-labels.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\model.onnx"; DestDir: "{app}\prism"; Flags: ignoreversion
#ifdef PrismScratchBundled
Source: "{#StageDir}\prism\scratch-match-model.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\scratch-match-manifest.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\scratch-model.onnx"; DestDir: "{app}\prism"; Flags: ignoreversion
#endif
Source: "{#StageDir}\prism\deformer-runtime.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\deformer_worker.py"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\prism\separation-model.json"; DestDir: "{app}\prism"; Flags: ignoreversion
Source: "{#StageDir}\START-HERE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StageDir}\licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Solstice"; Filename: "{app}\Solstice.exe"

; HKA writes to HKLM for an all-users install and to HKCU for a current-user install.
[Registry]
Root: HKA; Subkey: "Software\Classes\.equatorpreset"; ValueType: string; ValueName: ""; ValueData: "Solstice.EquatorPreset"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.equatorpreset\OpenWithProgids"; ValueType: string; ValueName: "Solstice.EquatorPreset"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\Solstice.EquatorPreset"; ValueType: string; ValueName: ""; ValueData: "Equator2 preset"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Solstice.EquatorPreset\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\Solstice.exe,0"
Root: HKA; Subkey: "Software\Classes\Solstice.EquatorPreset\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\Solstice.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Applications\Solstice.exe\SupportedTypes"; ValueType: string; ValueName: ".equatorpreset"; ValueData: ""; Flags: uninsdeletekey

[Run]
Filename: "{app}\Solstice.exe"; Description: "{cm:LaunchProgram,Solstice}"; Flags: nowait postinstall skipifsilent
