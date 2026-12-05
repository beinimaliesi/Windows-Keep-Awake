; Keep Awake 安装包脚本（Inno Setup 6.3+，需要 x64compatible 架构标识）
;
; 不直接调用本文件，统一由 tools/build_installer.ps1 传入以下定义：
;   /DAppVersion=<x.y.z>         版本号，取自 CMakeLists.txt
;   /DAppExe=<KeepAwake.exe 路径>
;   /DOutputDir=<产物目录>
;
; 安装包按全机安装：PrivilegesRequired=admin 时安装器请求管理员权限，
; {autopf} 解析为 {commonpf}（C:\Program Files），卸载项写入 HKLM。

#ifndef AppVersion
  #error 必须通过 /DAppVersion=<version> 传入版本号
#endif
#ifndef AppExe
  #error 必须通过 /DAppExe=<path> 传入可执行文件路径
#endif
#ifndef OutputDir
  #error 必须通过 /DOutputDir=<path> 传入产物目录
#endif

#define AppName "Keep Awake"
#define AppExeName "KeepAwake.exe"
#define AppPublisher "Keep Awake contributors"
#define AppUrl "https://github.com/beinimaliesi/Windows-Keep-Awake"
; 与 src/main.cpp 的命名互斥量一致。未加前缀的名字与 Local\ 前缀指向同一会话内对象，
; 因此这里不写 Local\，避免不同会话的命名空间差异。
#define AppMutexName "KeepAwake.SingleInstance"

[Setup]
; AppId 决定升级与卸载的识别，发布后不得修改。
AppId={{E41E3F59-5602-4865-BB46-E70417682A9D}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppPublisherURL={#AppUrl}
AppSupportURL={#AppUrl}/issues
AppUpdatesURL={#AppUrl}/releases
VersionInfoVersion={#AppVersion}
VersionInfoCompany={#AppPublisher}
VersionInfoDescription={#AppName} 安装程序
VersionInfoProductName={#AppName}
DefaultDirName={autopf}\Keep Awake
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; exe 静态导入的 DPI API 要求 Windows 10 1607（build 14393）及以上。
MinVersion=10.0.14393
LicenseFile=..\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=KeepAwake-{#AppVersion}-x64-setup
SetupIconFile=..\assets\app.ico
UninstallDisplayIcon={app}\{#AppExeName}
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; 安装/卸载前检测程序是否在运行，避免覆盖正在使用的 exe。
AppMutex={#AppMutexName}
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Code]
function RemoveAutoStartIfOwned(): Boolean;
var
  Value: String;
  Expected: String;
begin
  Result := False;
  if RegQueryStringValue(HKEY_CURRENT_USER,
       'Software\Microsoft\Windows\CurrentVersion\Run', 'Keep Awake', Value) then begin
    Expected := '"' + ExpandConstant('{app}\{#AppExeName}') + '"';
    if CompareText(Value, Expected) = 0 then
      Result := RegDeleteValue(HKEY_CURRENT_USER,
        'Software\Microsoft\Windows\CurrentVersion\Run', 'Keep Awake');
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    RemoveAutoStartIfOwned();
end;
