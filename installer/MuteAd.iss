; SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later
; ---------------------------------------------------------------------------
;  MuteAd — Inno Setup installer script (Windows x64)
;  Repository: https://github.com/Bitgaram-vtuber/obs-mutead-browser
;
;  Requires Inno Setup 7.1.1 (64-bit) or a newer 7.x:
;    https://jrsoftware.org/inno-setup/downloads
;
;  Build from the repository root, after the CI step
;  "Stage MuteAd-windows-x64 package folder" has produced
;  package\obs-studio\plugins\mutead\ :
;
;    ISCC.exe /DMyAppVersion=1.1.1 ^
;             /DSourceDir=<repo>\package\obs-studio\plugins\mutead ^
;             /DOutputDir=<repo>\dist ^
;             installer\MuteAd.iss
;
;  This file is UTF-8 with BOM. The Korean UI text relies on Inno Setup's
;  bundled official translation (compiler:Languages\Korean.isl, official
;  since Inno Setup 6.5.0).
; ---------------------------------------------------------------------------

; App version. The CI workflow passes /DMyAppVersion=<version>; the default
; here matches the latest published release.
#ifndef MyAppVersion
  #define MyAppVersion "1.1.1"
#endif

; Folder holding the staged plugin files (mutead.dll, bin\64bit\mutead.dll,
; data\locale\*.ini, LICENSE, LICENSE-GPL-2.0-or-later, LICENSING.md,
; THIRD_PARTY_NOTICES.md, README.md).
; The default is relative to this script: <repo>\package\obs-studio\plugins\mutead
#ifndef SourceDir
  #define SourceDir "..\package\obs-studio\plugins\mutead"
#endif

; Where MuteAd-windows-x64-setup.exe is written (relative to this script by default).
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

; Combined license text passed by CI via /DLicenseFilePath=... (defaults to the
; dual-license overview when compiled manually).
#ifndef LicenseFilePath
  #define LicenseFilePath "..\LICENSING.md"
#endif

#define MyAppName "MuteAd Browser (Ad-Block)"
#define MyAppPublisher "Bitgaram"
#define MyAppURL "https://github.com/Bitgaram-vtuber/obs-mutead-browser"

[Setup]
; Unique installer identity. Keep this GUID unchanged between releases so that
; a newer setup upgrades the previous installation instead of adding a second one.
AppId={{7E2B4C1A-5D3F-4A69-9C8B-1F0D6E9A2B47}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases/latest
AppCopyright=Copyright (c) 2026 Bitgaram
VersionInfoCompany={#MyAppPublisher}
VersionInfoDescription=MuteAd OBS Studio plugin installer (Windows x64)
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion}
VersionInfoProductTextVersion={#MyAppVersion}
VersionInfoVersion={#MyAppVersion}
VersionInfoCopyright=Copyright (c) 2026 Bitgaram

; --- Target platform -------------------------------------------------------
; SetupArchitecture=x64 builds a native 64-bit installer (Inno Setup 7), which
; also defaults ArchitecturesAllowed and ArchitecturesInstallIn64BitMode to
; x64compatible (x64 Windows, plus Arm64 Windows 11 through emulation).
SetupArchitecture=x64
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.19045

; --- Where MuteAd lives ----------------------------------------------------
; OBS Studio 33.x and 34.0+ load plugins from
;   %ProgramData%\obs-studio\plugins\mutead\
; The path is fixed by OBS, so the destination folder page is skipped.
PrivilegesRequired=admin
DefaultDirName={commonappdata}\obs-studio\plugins\mutead
DisableDirPage=yes
UsePreviousAppDir=no
DisableProgramGroupPage=yes
AllowNoIcons=yes

; --- Wizard pages and looks ------------------------------------------------
DisableWelcomePage=no
DisableReadyPage=no
DisableFinishedPage=no
LicenseFile={#LicenseFilePath}
WizardStyle=modern dynamic
WizardSizePercent=120
; English is listed first, so any Windows UI language other than Korean falls
; back to English; Korean Windows gets Korean automatically (no dialog).
ShowLanguageDialog=no
LanguageDetectionMethod=uilanguage

; --- Output and compression ------------------------------------------------
OutputDir={#OutputDir}
OutputBaseFilename=MuteAd-windows-x64-setup
Compression=lzma2/ultra64
SolidCompression=yes
SetupLogging=yes

; OBS is checked by our own friendly Retry/Cancel prompt (see [Code]) instead
; of the Windows Restart Manager.
CloseApplications=no
RestartIfNeededByRun=no

; --- Apps and Features entry -----------------------------------------------
UninstallDisplayName={#MyAppName} {#MyAppVersion}
; UninstallDisplayIcon is intentionally omitted: MuteAd ships no .ico file and
; mutead.dll carries no icon resource.

[Languages]
; english FIRST: Default.isl also acts as the fallback for every other language.
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "korean"; MessagesFile: "compiler:Languages\Korean.isl"

[Messages]
; ---- English (also the fallback for every non-Korean Windows UI language) ----
english.WelcomeLabel1=Welcome to MuteAd Setup
english.WelcomeLabel2=MuteAd is a free, open-source ad-blocking browser source for OBS Studio.%n%n· Installs to: C:\ProgramData\obs-studio\plugins\mutead\  (the official path for OBS 33.x · 34.0+)%n· Windows x64 · takes only a few seconds%n%nIf OBS Studio is open, please close it first — then click Next to continue.
english.LicenseLabel3=MuteAd is free, open-source software dual-licensed under BlueOak-1.0.0 OR GPL-2.0-or-later. BlueOak-1.0.0 is kept as the friendly, easy-to-read default, while GPL-2.0-or-later is also offered for OBS Studio (libobs) plugin binary compatibility (LICENSE-GPL-2.0-or-later and LICENSING.md are installed alongside). Please keep the credit and license intact, and choose "I accept the agreement" below to continue.
english.FinishedHeadingLabel=MuteAd is installed!
english.FinishedLabel=All done — MuteAd v{#MyAppVersion} is ready.%n%nRestart OBS Studio, click [+] in the Sources list, and add "MuteAd Browser (Ad-Block)".
english.ConfirmUninstall=Remove %1 from this PC?%n%nOnly the OBS plugin files in C:\ProgramData\obs-studio\plugins\mutead are removed.%nIn the next step you can choose whether to also delete your settings and cache.

; ---- Korean (chosen automatically on Korean Windows) ----
korean.WelcomeLabel1=MuteAd 설치에 오신 것을 환영합니다
korean.WelcomeLabel2=광고를 조용히 재우는 OBS 브라우저 소스, MuteAd를 설치합니다.%n%n· 설치 위치: C:\ProgramData\obs-studio\plugins\mutead\  (OBS 33.x · 34.0+ 공식 경로)%n· Windows x64 · 몇 초면 끝나요%n%nOBS Studio가 켜져 있다면 먼저 종료해 주시고, 준비되면 [다음]을 눌러 주세요.
korean.LicenseLabel3=MuteAd는 무료 오픈소스(BlueOak-1.0.0 OR GPL-2.0-or-later)입니다. 누구나 자유롭게 쓰고·고치고·나눌 수 있어요. 기본 라이선스는 읽기 쉽고 따뜻한 BlueOak-1.0.0(보증 없음 · 출처·라이선스 유지 · 30일 유예)이며, OBS Studio(libobs) 플러그인 바이너리 배포를 위해 GPL-2.0-or-later도 함께 열어 두었습니다(LICENSE-GPL-2.0-or-later·LICENSING.md가 함께 설치됩니다). 출처를 챙기고 세상을 조금 더 이롭게 쓰는 데 함께해 주시면 감사하겠습니다. 아래 공식 영문 원문을 확인하고 [동의합니다]를 눌러 주세요.
korean.FinishedHeadingLabel=MuteAd 설치 완료!
korean.FinishedLabel=설치가 끝났어요 — MuteAd v{#MyAppVersion} 준비 완료.%n%nOBS Studio를 다시 시작하고, 소스 목록의 [+]에서 [MuteAd 브라우저 (광고 차단)]을 추가해 주세요.
korean.ConfirmUninstall=%1을(를) 제거할까요?%n%nOBS 플러그인 파일(C:\ProgramData\obs-studio\plugins\mutead)만 지웁니다.%n다음 단계에서 설정·캐시 삭제 여부를 선택할 수 있어요.

[CustomMessages]
; ---- English ----
english.OBSRunning=OBS Studio is currently running.%n%nPlease close OBS Studio completely, then click Retry to continue.%nClick Cancel to exit Setup.
english.OBSRunningUninstall=OBS Studio is currently running.%n%nPlease close OBS Studio completely, then click Retry to continue removing MuteAd.
english.LaunchReadme=Open the MuteAd guide (GitHub README)
english.ReadmeURL=https://github.com/Bitgaram-vtuber/obs-mutead-browser/blob/main/README.en.md
english.ReadyInstallTo=Install location
english.ReadyContents=Files to install
english.ReadyItemMain=MuteAd Browser (Ad-Block) plugin v%1 (Windows x64)
english.ReadyItemCompat=Compatible with OBS Studio 33.x and 34.0+
english.ReadyItemLocale=Korean & English UI locale files (ko-KR, en-US)
english.ReadyItemDocs=LICENSE (BlueOak-1.0.0), LICENSE-GPL-2.0-or-later, LICENSING.md, THIRD_PARTY_NOTICES.md, README.md
english.ReadyNotes=Good to know
english.ReadyNoteOBS=Please close OBS Studio before installing.
english.ReadyNoteAfter=After installing, restart OBS and add [+] → "MuteAd Browser (Ad-Block)".
english.ReadyNoteKeep=Your existing OBS settings and filter cache are kept as they are.
english.UninstallRemoveSettings=Also remove your MuteAd settings and local data?%n%nYes: delete the filter settings (exception sites, custom rules, stats, etc.) and all local WebView2 cache and login data.%nNo (default): keep the settings and local data.

; ---- Korean ----
korean.OBSRunning=OBS Studio가 실행 중입니다.%n%n플러그인을 안전하게 설치하려면 OBS Studio를 완전히 종료한 뒤 [다시 시도]를 눌러 주세요.%n[취소]를 누르면 설치를 종료합니다.
korean.OBSRunningUninstall=OBS Studio가 실행 중입니다.%n%n플러그인을 깔끔하게 제거하려면 OBS Studio를 완전히 종료한 뒤 [다시 시도]를 눌러 주세요.
korean.LaunchReadme=MuteAd 사용 안내 열기 (GitHub README)
korean.ReadmeURL=https://github.com/Bitgaram-vtuber/obs-mutead-browser
korean.ReadyInstallTo=설치 위치
korean.ReadyContents=설치할 파일
korean.ReadyItemMain=MuteAd 브라우저 (광고 차단) 플러그인 v%1 (Windows x64)
korean.ReadyItemCompat=OBS Studio 33.x · 34.0+ 호환
korean.ReadyItemLocale=한국어·영어 UI 언어 파일 (ko-KR, en-US)
korean.ReadyItemDocs=LICENSE (BlueOak-1.0.0), LICENSE-GPL-2.0-or-later, LICENSING.md, THIRD_PARTY_NOTICES.md, README.md
korean.ReadyNotes=참고
korean.ReadyNoteOBS=설치 전에 OBS Studio를 꼭 종료해 주세요.
korean.ReadyNoteAfter=설치 후 OBS를 다시 시작하면 [+] → [MuteAd 브라우저 (광고 차단)]이 나타나요.
korean.ReadyNoteKeep=기존 OBS 설정과 필터 캐시는 그대로 유지됩니다.
korean.UninstallRemoveSettings=MuteAd 필터 설정과 로컬 데이터도 함께 지울까요?%n%n[예]: 필터 설정(예외 사이트·커스텀 규칙·통계 등)과 WebView2 캐시·로그인 데이터까지 완전 삭제합니다.%n[아니요](기본): 설정과 로컬 데이터를 그대로 유지합니다.

[Files]
; Layout matches the MuteAd-windows-x64.zip package and the official
; %ProgramData%\obs-studio\plugins\mutead\ layout documented in README.md:
;   mutead.dll              <- module loaded by the OBS 33 loader
;   bin\64bit\mutead.dll    <- same file, classic folder layout
;   data\locale\*.ini       <- OBS locale strings (ko-KR, en-US)
;   LICENSE, LICENSE-GPL-2.0-or-later, LICENSING.md, THIRD_PARTY_NOTICES.md, README.md
Source: "{#SourceDir}\mutead.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\bin\64bit\mutead.dll"; DestDir: "{app}\bin\64bit"; Flags: ignoreversion
Source: "{#SourceDir}\data\locale\en-US.ini"; DestDir: "{app}\data\locale"; Flags: ignoreversion
Source: "{#SourceDir}\data\locale\ko-KR.ini"; DestDir: "{app}\data\locale"; Flags: ignoreversion
Source: "{#SourceDir}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\LICENSE-GPL-2.0-or-later"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\LICENSING.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Run]
; Optional checkbox on the finish page (unchecked by default).
; Filename picks the README matching the installer UI language:
;   korean  -> repository root (Korean README.md)
;   english -> README.en.md (also the fallback for every other UI language)
Filename: "{cm:ReadmeURL}"; Description: "{cm:LaunchReadme}"; Flags: postinstall shellexec nowait unchecked

[Code]
// Returns True when OBS Studio (obs64.exe) is running.
function IsOBSRunning: Boolean;
var
  ResultCode: Integer;
  OutputFile: String;
  Lines: TArrayOfString;
  I: Integer;
  Ran: Boolean;
begin
  Result := False;
  OutputFile := ExpandConstant('{tmp}\mutead-obs-check.txt');
  DeleteFile(OutputFile);
  Ran := Exec(ExpandConstant('{cmd}'), '/C tasklist /FI "IMAGENAME eq obs64.exe" /NH > "' + OutputFile + '"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  if Ran and LoadStringsFromFile(OutputFile, Lines) then
  begin
    I := 0;
    while (I < GetArrayLength(Lines)) and (not Result) do
    begin
      if Pos('obs64.exe', Lowercase(Lines[I])) > 0 then
        Result := True;
      I := I + 1;
    end;
  end;
  DeleteFile(OutputFile);
end;

function InitializeSetup: Boolean;
begin
  Result := True;
  while IsOBSRunning do
  begin
    if SuppressibleMsgBox(CustomMessage('OBSRunning'), mbConfirmation, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then
    begin
      Result := False;
      Exit;
    end;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if IsOBSRunning then
    Result := CustomMessage('OBSRunning');
end;

function InitializeUninstall: Boolean;
begin
  Result := True;
  while IsOBSRunning do
  begin
    if SuppressibleMsgBox(CustomMessage('OBSRunningUninstall'), mbConfirmation, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then
    begin
      Result := False;
      Exit;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  // Default (IDNO) keeps the user's filter settings; only an explicit Yes removes them.
  if CurUninstallStep = usUninstall then
  begin
    if SuppressibleMsgBox(CustomMessage('UninstallRemoveSettings'), mbConfirmation, MB_YESNO, IDNO) = IDYES then
    begin
      DelTree(ExpandConstant('{userappdata}\obs-studio\plugin_config\mutead'), True, True, True);
      // Remove the entire local data folder, including the WebView2 profile/cache
      // ({localappdata}\MuteAd\WebView2) and filter cache.
      DelTree(ExpandConstant('{localappdata}\MuteAd'), True, True, True);
    end;
  end;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result :=
    CustomMessage('ReadyInstallTo') + NewLine +
    Space + ExpandConstant('{app}') + NewLine + NewLine +
    CustomMessage('ReadyContents') + NewLine +
    Space + FmtMessage(CustomMessage('ReadyItemMain'), ['{#MyAppVersion}']) + NewLine +
    Space + CustomMessage('ReadyItemCompat') + NewLine +
    Space + CustomMessage('ReadyItemLocale') + NewLine +
    Space + CustomMessage('ReadyItemDocs') + NewLine + NewLine +
    CustomMessage('ReadyNotes') + NewLine +
    Space + CustomMessage('ReadyNoteOBS') + NewLine +
    Space + CustomMessage('ReadyNoteAfter') + NewLine +
    Space + CustomMessage('ReadyNoteKeep');
end;
