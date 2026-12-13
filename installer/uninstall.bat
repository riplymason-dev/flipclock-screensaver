@echo off
chcp 65001 >nul
setlocal
net session >nul 2>&1
if %errorlevel% neq 0 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)
reg query "HKCU\Control Panel\Desktop" /v SCRNSAVE.EXE 2>nul | find /i "FlipClock.scr" >nul
if %errorlevel% equ 0 (
    reg delete "HKCU\Control Panel\Desktop" /v SCRNSAVE.EXE /f >nul
    reg add "HKCU\Control Panel\Desktop" /v ScreenSaveActive /t REG_SZ /d 0 /f >nul
)
del /f /q "%SystemRoot%\System32\FlipClock.scr" >nul 2>&1
reg delete "HKCU\Software\FlipClockScreensaver" /f >nul 2>&1
echo Заставка «Перекидные часы» удалена.
pause
endlocal
