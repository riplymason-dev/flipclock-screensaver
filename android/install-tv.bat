@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"
set P=com.artezweb.flipclock
title FlipClock: установка на ТВ-приставку

if not exist FlipClock.apk (
  echo Рядом с этим файлом должен лежать FlipClock.apk. Распакуйте весь архив в одну папку.
  goto end
)

set ADB=adb
where adb >nul 2>nul
if not errorlevel 1 goto connect
for /d %%D in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\Google.PlatformTools*") do set "ADB=%%D\platform-tools\adb.exe"
if not "%ADB%"=="adb" goto connect
echo Ставлю adb, официальную программу Google для связи с Android...
winget install --id Google.PlatformTools -e --accept-source-agreements --accept-package-agreements
for /d %%D in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\Google.PlatformTools*") do set "ADB=%%D\platform-tools\adb.exe"

:connect
echo.
echo На приставке должна быть включена отладка (см. ИНСТРУКЦИЯ.txt).
echo.
set PAIR=
set /p PAIR=Адрес из окна «Подключить с помощью кода» (если такого окна нет, просто Enter): 
if not "%PAIR%"=="" "%ADB%" pair %PAIR%
set ADDR=
set /p ADDR=IP-адрес приставки, например 192.168.1.50 (или адрес с портом 192.168.1.50:37123): 
if "%ADDR%"=="" goto connect
echo %ADDR%| find ":" >nul || set ADDR=%ADDR%:5555
"%ADB%" connect %ADDR%
echo Если на телевизоре появился вопрос об отладке, выберите «Разрешить».
pause
"%ADB%" -s %ADDR% get-state >nul 2>nul
if errorlevel 1 (
  echo Не удалось подключиться. Проверьте адрес и отладку и попробуйте ещё раз.
  goto connect
)

"%ADB%" -s %ADDR% install -r FlipClock.apk
if errorlevel 1 goto end
"%ADB%" -s %ADDR% shell pm grant %P% android.permission.WRITE_SECURE_SETTINGS
"%ADB%" -s %ADDR% shell appops set %P% WRITE_SETTINGS allow
"%ADB%" -s %ADDR% shell settings put secure screensaver_enabled 1
"%ADB%" -s %ADDR% shell settings put secure screensaver_activate_on_sleep 1
"%ADB%" -s %ADDR% shell settings put secure screensaver_components %P%/.FlipDream
"%ADB%" -s %ADDR% shell settings put system screen_off_timeout 600000
"%ADB%" -s %ADDR% shell am start -n %P%/.SettingsActivity
echo.
echo Готово. FlipClock выбран заставкой и включится через 10 минут простоя.
echo Время и вид меняются на телевизоре в приложении FlipClock.

:end
echo.
pause
