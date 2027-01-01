@echo off
chcp 65001 >nul
setlocal EnableExtensions
mode con: cols=70 lines=26 >nul 2>&1
title MuteAd Uninstaller

:: 1. Check Administrator privileges and auto-elevate via UAC
net session >nul 2>&1
if not "%ERRORLEVEL%"=="0" goto elevate
goto detect_lang

:elevate
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   [ 관리자 권한 확인 / Administrator Rights ]
echo.
echo   잠깐만요! 플러그인 폴더를 정리하려면 관리자 권한이 필요해요.
echo   곧 뜨는 안내 창에서 [예]를 눌러 주시면 바로 도와드릴게요! :)
echo.
echo   Hold on! Removing the plugin folder needs administrator rights.
echo   Please click [Yes] on the prompt that pops up! :)
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs" >nul 2>&1
if not "%ERRORLEVEL%"=="0" goto elevate_fail
exit /b 0

:elevate_fail
echo.
echo   [!] 관리자 권한 창이 열리지 않았어요 (또는 취소하셨어요).
echo       다시 실행하시거나 우클릭 - [관리자 권한으로 실행]을 눌러 주세요!
echo   [!] Admin prompt was cancelled or could not open.
echo       Right-click this file and select "Run as administrator".
goto end_fail

:detect_lang
set "LANG=en"
for /f "usebackq delims=" %%L in (`powershell -NoProfile -Command "if(@((Get-UICulture).Name,(Get-Culture).Name,(Get-WinSystemLocale).Name)-match'^ko'){'ko'}else{'en'}"`) do set "LANG=%%L"
if /I "%LANG%"=="ko" goto ko_main
goto en_main

:: ====================================================================
:: KOREAN UI
:: ====================================================================
:ko_main
title MuteAd 제거 도우미
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo                      :: MuteAd 깔끔한 제거 도우미 ::
echo.
echo   [1/3] OBS Studio가 꺼져 있는지 확인하고 있어요...
tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul
if "%ERRORLEVEL%"=="0" goto ko_obs_running
echo         - OK! OBS가 종료되어 있어요.
echo.
set "PLUGIN_DIR=C:\ProgramData\obs-studio\plugins\mutead"
set "CONFIG_DIR=%APPDATA%\obs-studio\plugin_config\mutead"
set "CACHE_DIR=%LOCALAPPDATA%\MuteAd"
echo   [2/3] 어떻게 정리할지 골라 주세요!
echo   +--------------------------------------------------------------+
echo   ^|                                                              ^|
echo   ^|   1 : 플러그인만 제거  (필터 설정·로그인 정보 안전하게 유지) ^|
echo   ^|   2 : 흔적 없이 완전 삭제  (설정·통계·쿠키·캐시까지 전부)    ^|
echo   ^|   3 : 삭제 취소할게요  (아무것도 지우지 않고 닫기 · 기본값)  ^|
echo   ^|                                                              ^|
echo   +--------------------------------------------------------------+
echo.
set "CHOICE="
set /P "CHOICE=   번호를 입력해 주세요 (1 / 2 / 3, Enter = 취소): "
if "%CHOICE%"=="1" goto ko_remove_plugin_only
if "%CHOICE%"=="2" goto ko_remove_full
goto ko_cancelled

:ko_cancelled
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [취소] 아무것도 지우지 않고 그대로 두었어요!               ^|
echo   ^|          언제든 다시 필요할 때 실행해 주세요 :)              ^|
echo   +--------------------------------------------------------------+
goto end_ok

:ko_remove_plugin_only
echo.
echo   [3/3] MuteAd 플러그인 파일을 정리하고 있어요...
if not exist "%PLUGIN_DIR%" goto ko_no_plugin_keep
rmdir /S /Q "%PLUGIN_DIR%"
if exist "%PLUGIN_DIR%" goto ko_remove_fail
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [완료] 플러그인만 깔끔하게 제거했어요!                     ^|
echo   ^|          필터 설정과 로그인 정보는 안전하게 남겨 두었어요.   ^|
echo   ^|          그동안 MuteAd를 사용해 주셔서 정말 감사해요 :)      ^|
echo   +--------------------------------------------------------------+
goto end_ok

:ko_no_plugin_keep
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [완료] 지울 플러그인이 이미 없었어요!                      ^|
echo   ^|          필터 설정과 로그인 정보는 그대로 유지했어요.        ^|
echo   ^|          그동안 MuteAd를 사용해 주셔서 정말 감사해요 :)      ^|
echo   +--------------------------------------------------------------+
goto end_ok

:ko_remove_full
echo.
echo   [3/3] 플러그인·설정·로그인 캐시를 모두 정리하고 있어요...
if exist "%PLUGIN_DIR%" rmdir /S /Q "%PLUGIN_DIR%"
if exist "%PLUGIN_DIR%" goto ko_remove_fail
if exist "%CONFIG_DIR%" rmdir /S /Q "%CONFIG_DIR%"
if exist "%CACHE_DIR%" rmdir /S /Q "%CACHE_DIR%"
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [완료] 설정·통계·로그인 캐시까지 흔적 없이 삭제했어요!     ^|
echo   ^|          그동안 MuteAd를 사용해 주셔서 정말 감사해요 :)      ^|
echo   +--------------------------------------------------------------+
goto end_ok

:ko_obs_running
echo.
echo   [!] OBS Studio가 아직 켜져 있어요.
echo       OBS를 완전히 닫은 뒤 이 파일을 다시 실행해 주세요!
goto end_fail

:ko_remove_fail
echo.
echo   [!] 플러그인 폴더 삭제에 실패했어요.
echo       OBS가 완전히 종료되었는지 확인한 뒤 다시 시도해 주세요.
goto end_fail

:: ====================================================================
:: ENGLISH UI (Default fallback)
:: ====================================================================
:en_main
title MuteAd Uninstaller
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo                        :: MuteAd Friendly Uninstaller ::
echo.
echo   [1/3] Checking if OBS Studio is closed...
tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul
if "%ERRORLEVEL%"=="0" goto en_obs_running
echo         - OK! OBS Studio is closed.
echo.
set "PLUGIN_DIR=C:\ProgramData\obs-studio\plugins\mutead"
set "CONFIG_DIR=%APPDATA%\obs-studio\plugin_config\mutead"
set "CACHE_DIR=%LOCALAPPDATA%\MuteAd"
echo   [2/3] Please choose what you would like to do:
echo   +--------------------------------------------------------------+
echo   ^|                                                              ^|
echo   ^|   1 : Remove plugin only  (keep your settings and logins)    ^|
echo   ^|   2 : Full removal  (wipe settings, stats, and cache too)    ^|
echo   ^|   3 : Cancel  (keep everything and exit - default)           ^|
echo   ^|                                                              ^|
echo   +--------------------------------------------------------------+
echo.
set "CHOICE="
set /P "CHOICE=   Enter a number (1 / 2 / 3, Enter = Cancel): "
if "%CHOICE%"=="1" goto en_remove_plugin_only
if "%CHOICE%"=="2" goto en_remove_full
goto en_cancelled

:en_cancelled
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [Cancelled] Nothing was deleted. Everything is safe!       ^|
echo   ^|               Run this again anytime you need it :)          ^|
echo   +--------------------------------------------------------------+
goto end_ok

:en_remove_plugin_only
echo.
echo   [3/3] Removing MuteAd plugin files...
if not exist "%PLUGIN_DIR%" goto en_no_plugin_keep
rmdir /S /Q "%PLUGIN_DIR%"
if exist "%PLUGIN_DIR%" goto en_remove_fail
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [Done] MuteAd plugin has been removed!                     ^|
echo   ^|          Your settings and login data were kept safe.        ^|
echo   ^|          Thank you for using MuteAd :)                       ^|
echo   +--------------------------------------------------------------+
goto end_ok

:en_no_plugin_keep
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [Done] Plugin folder was already gone!                     ^|
echo   ^|          Your settings and login data were kept safe.        ^|
echo   ^|          Thank you for using MuteAd :)                       ^|
echo   +--------------------------------------------------------------+
goto end_ok

:en_remove_full
echo.
echo   [3/3] Removing plugin, settings, stats, and cache...
if exist "%PLUGIN_DIR%" rmdir /S /Q "%PLUGIN_DIR%"
if exist "%PLUGIN_DIR%" goto en_remove_fail
if exist "%CONFIG_DIR%" rmdir /S /Q "%CONFIG_DIR%"
if exist "%CACHE_DIR%" rmdir /S /Q "%CACHE_DIR%"
cls
echo.
echo   +--------------------------------------------------------------+
echo   ^|                   MuteAd for OBS Studio                      ^|
echo   ^|                Friendly Uninstaller / 제거 도우미            ^|
echo   +--------------------------------------------------------------+
echo.
echo   +--------------------------------------------------------------+
echo   ^|   [Done] Full removal complete - no settings or cache left!  ^|
echo   ^|          Thank you for using MuteAd :)                       ^|
echo   +--------------------------------------------------------------+
goto end_ok

:en_obs_running
echo.
echo   [!] OBS Studio is still running.
echo       Please close OBS completely and run this file again!
goto end_fail

:en_remove_fail
echo.
echo   [!] Could not remove the plugin folder.
echo       Make sure OBS is completely closed and try again.
goto end_fail

:end_ok
echo.
pause
endlocal
exit /b 0

:end_fail
echo.
pause
endlocal
exit /b 1
