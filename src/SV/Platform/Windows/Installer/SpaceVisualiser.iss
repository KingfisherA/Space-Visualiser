; Space Visualiser's Windows installer, for Inno Setup 6.7 or later. Compiled by the package target
; (cmake/SVInstaller.cmake), which defines:
;
;   AppVersion   Space Visualiser's version, e.g. 1.0.0
;   Arch         x64 or arm64: the architecture SV.exe was built for
;   StageDir     where the package target installed the Application component (StageDir\Application)
;                and, with HasData=1, the Data component (StageDir\Data)
;   HasData      1 to include the textures and catalogues as an optional component
;   VCRedist     Visual Studio's vc_redist.<Arch>.exe
;   OutputDir    where SpaceVisualiser-<AppVersion>-<Arch>-Setup.exe is written
;
; The images are made by Scripts/MakeInstallerImages.ps1.

#if Ver < EncodeVer(6, 7, 0)
  #error Inno Setup 6.7 or later is needed (WizardStyle windows11 and WizardBackColor)
#endif
#ifndef AppVersion
  #error Compile with the package target: cmake --build <build> --target package
#endif
#if Arch != "x64" && Arch != "arm64"
  #error Arch must be x64 or arm64
#endif

#define AppName "Space Visualiser"
#define AppExe "SV.exe"
#define RepoDir SourcePath + "..\..\..\..\..\"
#define ArchName Arch == "arm64" ? "ARM64" : "x64"
; The C++ runtime SV was built against: installed when the machine's is missing or older
#define VCRedistName ExtractFileName(VCRedist)
#define VCRedistVersion GetVersionNumbersString(VCRedist)

[Setup]
; One AppId for both architectures: installing one replaces the other
AppId={{894539AA-E669-4D3E-BA5D-4AB755320DE8}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Kingfishera
VersionInfoVersion={#AppVersion}
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} {#ArchName} Setup
DefaultDirName={autopf}\{#AppName}
DisableProgramGroupPage=yes
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\bin\{#AppExe}
OutputDir={#OutputDir}
OutputBaseFilename=SpaceVisualiser-{#AppVersion}-{#Arch}-Setup
Compression=lzma2/max
SolidCompression=yes
; Administrator: the Visual C++ Redistributable is installed for the whole machine
PrivilegesRequired=admin
#if Arch == "arm64"
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
#else
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#endif
MinVersion=10.0.17763
CloseApplications=yes

; ---- Theme: the night sky of the icon, in Windows' light or dark mode -----------------------------
WizardStyle=modern dynamic windows11
SetupIconFile={#RepoDir}Icons\SpaceVisualiser.ico
WizardImageFile=WizardImage-202x386.png,WizardImage-269x515.png,WizardImage-336x643.png,WizardImage-403x772.png,WizardImage-430x824.png,WizardImage-534x1022.png
WizardImageBackColor=#03060f
WizardSmallImageFile=WizardSmallImage-58.png,WizardSmallImage-77.png,WizardSmallImage-97.png,WizardSmallImage-116.png,WizardSmallImage-124.png,WizardSmallImage-159.png
WizardBackColor=#f4f6fc
WizardBackColorDynamicDark=#0d1428
WizardSmallImageBackColor=#f4f6fc
WizardSmallImageBackColorDynamicDark=#0d1428
; Inno Setup skips the Welcome page by default: show it, with the wizard image
DisableWelcomePage=no

[Messages]
WelcomeLabel2=This will install [name/ver] ({#ArchName}) on your computer.%n%nFly around the Sun, the planets and their moons, comets and asteroids, the nearby stars and the galaxies.%n%nSpace Visualiser renders with your computer's own graphics driver (OpenGL 4.1 or Vulkan 1.3).
BeveledLabel={#AppName} {#AppVersion} · {#ArchName}

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

#if HasData == "1"
[Types]
Name: full; Description: "Full installation"
Name: compact; Description: "Space Visualiser only"
Name: custom; Description: "Custom installation"; Flags: iscustom

[Components]
Name: app; Description: "Space Visualiser"; Types: full compact custom; Flags: fixed
Name: data; Description: "Planet textures and astronomical catalogues"; Types: full
#endif

[Files]
Source: "{#StageDir}\Application\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#if HasData == "1"
Source: "{#StageDir}\Data\*"; DestDir: "{app}"; Components: data; Flags: ignoreversion recursesubdirs createallsubdirs
#endif
; Run by PrepareToInstall below when needed, never installed
Source: "{#VCRedist}"; Flags: dontcopy

[InstallDelete]
; A previous version's files (Mesa's DLLs are never installed, but remove any left in bin by hand)
Type: files; Name: "{app}\bin\opengl32.dll"

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\bin\{#AppExe}"; WorkingDir: "{app}\bin"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\bin\{#AppExe}"; WorkingDir: "{app}\bin"; Tasks: desktopicon

[Run]
Filename: "{app}\bin\{#AppExe}"; WorkingDir: "{app}\bin"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
const
  PF_AVX2_INSTRUCTIONS_AVAILABLE = 40;
  VCRuntimeKey = 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\{#Arch}';

var
  RedistPage: TOutputMarqueeProgressWizardPage;
  RedistNeedsRestart: Boolean;

function IsProcessorFeaturePresent(ProcessorFeature: DWORD): Boolean;
  external 'IsProcessorFeaturePresent@kernel32.dll stdcall';

// The installed Visual C++ runtime for {#Arch}, from the key its redistributable writes
function ReadVCRuntimeVersion(RootKey: Integer; var Version: Int64): Boolean;
var
  Installed, Major, Minor, Bld, Rbld: Cardinal;
begin
  Result := RegQueryDWordValue(RootKey, VCRuntimeKey, 'Installed', Installed) and (Installed = 1) and
            RegQueryDWordValue(RootKey, VCRuntimeKey, 'Major', Major) and
            RegQueryDWordValue(RootKey, VCRuntimeKey, 'Minor', Minor) and
            RegQueryDWordValue(RootKey, VCRuntimeKey, 'Bld', Bld);
  if Result then
  begin
    if not RegQueryDWordValue(RootKey, VCRuntimeKey, 'Rbld', Rbld) then
      Rbld := 0;
    Version := PackVersionComponents(Major, Minor, Bld, Rbld);
  end;
end;

function VCRuntimeNeeded: Boolean;
var
  Installed, Required: Int64;
begin
  if not StrToVersion('{#VCRedistVersion}', Required) then
    RaiseException('Bad Visual C++ Redistributable version {#VCRedistVersion}');
  if ReadVCRuntimeVersion(HKLM64, Installed) or ReadVCRuntimeVersion(HKLM32, Installed) then
    Result := ComparePackedVersion(Installed, Required) < 0
  else
    Result := True;
  Log(Format('Visual C++ runtime ({#Arch}) needed: %d (bundled {#VCRedistVersion})', [Ord(Result)]));
end;

function InitializeSetup: Boolean;
begin
  Result := True;
#if Arch == "x64"
  // The x64 build uses AVX2 (Haswell, Excavator or later). Windows on Arm emulates it.
  if not IsArm64 and not IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) then
    Result := SuppressibleMsgBox('This version of {#AppName} needs a processor with AVX2 ' +
      '(Intel Haswell, AMD Excavator or later), which Windows does not report on this computer.' + #13#10#13#10 +
      'Install anyway?', mbError, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES;
  if not Result then
    Exit;
#endif
  // No software renderer is installed: SV needs a GPU driver, which also installs the Vulkan loader
  if not FileExists(ExpandConstant('{sys}\vulkan-1.dll')) then
    Result := SuppressibleMsgBox('{#AppName} renders with your graphics driver, but no Vulkan driver ' +
      'was found (vulkan-1.dll is missing), so {#AppName} will not start until one is installed.' + #13#10#13#10 +
      'Install the latest graphics driver from your computer''s or graphics card''s manufacturer.' + #13#10#13#10 +
      'Install {#AppName} anyway?', mbInformation, MB_YESNO, IDYES) = IDYES;
end;

procedure InitializeWizard;
begin
  RedistPage := CreateOutputMarqueeProgressPage('Installing the Microsoft Visual C++ Redistributable',
    '{#AppName} needs the Visual C++ runtime libraries {#VCRedistVersion} or later.');
end;

// Installs the Visual C++ runtime first, when it is missing or older than the one SV was built with
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  Result := '';
  if not VCRuntimeNeeded then
    Exit;
  RedistPage.SetText('Installing the Microsoft Visual C++ Redistributable ({#ArchName})...', '');
  RedistPage.Show;
  try
    RedistPage.Animate;
    ExtractTemporaryFile('{#VCRedistName}');
    if not Exec(ExpandConstant('{tmp}\{#VCRedistName}'), '/install /quiet /norestart', '',
                SW_HIDE, ewWaitUntilTerminated, ResultCode) then
      Result := 'The Microsoft Visual C++ Redistributable could not be started: ' + SysErrorMessage(ResultCode)
    else
    begin
      Log(Format('{#VCRedistName} exited with %d', [ResultCode]));
      case ResultCode of
        0, 1638: ; // Installed, or a newer version already is
        1641, 3010: RedistNeedsRestart := True;
      else
        Result := Format('The Microsoft Visual C++ Redistributable failed to install (error %d).', [ResultCode]);
      end;
    end;
  finally
    RedistPage.Hide;
  end;
end;

function NeedRestart: Boolean;
begin
  Result := RedistNeedsRestart;
end;
