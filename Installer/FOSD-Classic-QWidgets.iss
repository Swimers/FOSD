; FOSD-Classic-QWidgets Windows Installer (Inno Setup 6)
; Built via Installer/Build-Installer.ps1 (invoking ISCC.exe).

#ifndef AppVersion
  #define AppVersion "3.6.8"
#endif
#ifndef NumericVersion
  #define NumericVersion "3.6.8.0"
#endif
#ifndef AppProduct
  #define AppProduct "FOSD-Classic-QWidgets"
#endif
#ifndef AppExeName
  #define AppExeName "FOSD-Classic-QWidgets.exe"
#endif
#ifndef AppDisplayName
  #define AppDisplayName "FOSD ���˴��н������λ��"
#endif
#ifndef AppPublisher
  #define AppPublisher "FOSD Team"
#endif
#ifndef AppURL
  #define AppURL "https://github.com/Swimers/FOSD"
#endif
#ifndef PayloadDir
  #error "PayloadDir must be defined via /DPayloadDir=<path>."
#endif
#ifndef OutputDir
  #define OutputDir "..\Release"
#endif
#ifndef OutputBaseFilename
  #define OutputBaseFilename AppProduct + "-" + AppVersion + "-win64-Setup"
#endif
#ifndef AppIcon
  #define AppIcon "..\ui\FOSD-Classic-QWidgets\resources\icons\xidian.ico"
#endif
#ifndef LicenseFile
  #define LicenseFile "..\LICENSE"
#endif

[Setup]
AppId={{8E5F2C9A-4B3D-4E7A-9F1C-6D2A8B4E1C50}
AppName={#AppDisplayName}
AppVersion={#AppVersion}
AppVerName={#AppDisplayName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
AppUpdatesURL={#AppURL}/releases
VersionInfoVersion={#NumericVersion}
VersionInfoProductName={#AppProduct}
VersionInfoProductTextVersion={#AppVersion}
VersionInfoDescription={#AppDisplayName} Setup

; Per-user installation avoids UAC and keeps config/parameters.ini and
; sibling <InstallDir>.updater writable for in-app updates.
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DefaultDirName={autopf}\FOSD
DefaultGroupName=FOSD
UsePreviousAppDir=yes
UsePreviousGroup=yes
UsePreviousTasks=yes
AllowNoIcons=yes
DirExistsWarning=auto
DisableProgramGroupPage=auto

; Visuals & language
WizardStyle=modern
SetupIconFile={#AppIcon}
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppDisplayName}
LicenseFile={#LicenseFile}
ShowLanguageDialog=auto

; Running app handling (for in-place upgrades and clean uninstalls)
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.dll
RestartApplications=no

; Compression & output
Compression=lzma2/ultra64
SolidCompression=yes
LZMAUseSeparateProcess=yes
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}

[Languages]
Name: "chinesesimp"; MessagesFile: "languages\ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
chinesesimp.CreateDesktopIcon=���������ݷ�ʽ(&D)
chinesesimp.CreateDataFolderIcon=�ڿ�ʼ�˵���������Ŀ¼��ݷ�ʽ(&F)
chinesesimp.DataFolderShortcut=����Ŀ¼
chinesesimp.UserGuideShortcut=�û�ʹ��ָ��
chinesesimp.PromptDeleteUserData=�Ƿ�ͬʱɾ���û����ã�config\parameters.ini������������Ŀ¼��data����%n%nѡ�񡰷񡱽�������Ĳ������á�ģ�ͺͲɼ����ݡ�
english.CreateDesktopIcon=Create a &desktop shortcut
english.CreateDataFolderIcon=Create a Start Menu shortcut to the &data folder
english.DataFolderShortcut=Data Directory
english.UserGuideShortcut=User Guide
english.PromptDeleteUserData=Do you also want to remove user configuration (config\parameters.ini) and local data (data)?%n%nChoose "No" to keep your settings, models, and recorded data.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "datafoldericon"; Description: "{cm:CreateDataFolderIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[InstallDelete]
; Clear runtime libraries and updater helpers before writing new files so
; upgraded installs do not retain stale Qt/VTK DLLs from earlier versions.
Type: filesandordirs; Name: "{app}\lib"
Type: filesandordirs; Name: "{app}\Updater"

[Dirs]
Name: "{app}\config"
Name: "{app}\data"

[Files]
; Core application, runtime libraries, default config template, QSS, docs and Updater.
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Excludes: "data\Model\*"; Flags: ignoreversion recursesubdirs createallsubdirs
; Bundled default models: install if missing without overwriting user-modified local models.
Source: "{#PayloadDir}\data\Model\*"; DestDir: "{app}\data\Model"; Flags: ignoreversion recursesubdirs createallsubdirs onlyifdoesntexist skipifsourcedoesntexist

[Icons]
Name: "{group}\{#AppDisplayName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"
Name: "{group}\{cm:UserGuideShortcut}"; Filename: "{code:GetUserGuideFile}"; Check: HasUserGuide
Name: "{group}\{cm:DataFolderShortcut}"; Filename: "{app}\data"; Tasks: datafoldericon
Name: "{group}\{cm:UninstallProgram,{#AppDisplayName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppDisplayName}"; Filename: "{app}\{#AppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppDisplayName, '&', '&&')}}"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; Remove managed runtime directories (including files added later by Updater)
; and the sibling Updater transaction state folder.
Type: filesandordirs; Name: "{app}\lib"
Type: filesandordirs; Name: "{app}\Updater"
Type: filesandordirs; Name: "{app}\docs"
Type: filesandordirs; Name: "{app}.updater"
Type: files; Name: "{app}\config\core-defaults.ini"
Type: files; Name: "{app}\config\BUILD-INFO.json"
Type: files; Name: "{app}\config\SHA256SUMS.txt"
Type: files; Name: "{app}\qt.conf"
Type: dirifempty; Name: "{app}\config"
Type: dirifempty; Name: "{app}"

[Code]
function GetUserGuideFile(Param: String): String;
var
  Candidate: String;
begin
  Candidate := ExpandConstant('{app}\docs\user-guide.html');
  if FileExists(Candidate) then
  begin
    Result := Candidate;
    Exit;
  end;
  Candidate := ExpandConstant('{app}\docs\�������λ��ʹ��ָ��-V1.0.html');
  if FileExists(Candidate) then
  begin
    Result := Candidate;
    Exit;
  end;
  Result := '';
end;

function HasUserGuide: Boolean;
begin
  Result := GetUserGuideFile('') <> '';
end;

function HasPurgeUserDataSwitch: Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
  begin
    if CompareText(ParamStr(I), '/PURGEUSERDATA') = 0 then
    begin
      Result := True;
      Exit;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  AppDir: String;
  UpdaterStateDir: String;
  ParamsFile: String;
  DataDir: String;
  ConfigDir: String;
  ShouldPurge: Boolean;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    AppDir := ExpandConstant('{app}');
    UpdaterStateDir := AppDir + '.updater';
    if DirExists(UpdaterStateDir) then
      DelTree(UpdaterStateDir, True, True, True);

    ParamsFile := AppDir + '\config\parameters.ini';
    DataDir := AppDir + '\data';
    ConfigDir := AppDir + '\config';

    if FileExists(ParamsFile) or DirExists(DataDir) then
    begin
      if UninstallSilent then
        ShouldPurge := HasPurgeUserDataSwitch
      else
        ShouldPurge := (MsgBox(ExpandConstant('{cm:PromptDeleteUserData}'),
          mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES);

      if ShouldPurge then
      begin
        if FileExists(ParamsFile) then
          DeleteFile(ParamsFile);
        if DirExists(DataDir) then
          DelTree(DataDir, True, True, True);
        RemoveDir(ConfigDir);
        if DirExists(AppDir + '\\logs') then DelTree(AppDir + '\\logs', True, True, True);
        if DirExists(AppDir + '\\CrashDumps') then DelTree(AppDir + '\\CrashDumps', True, True, True);
        RemoveDir(AppDir);
      end;
    end;
  end;
end;
