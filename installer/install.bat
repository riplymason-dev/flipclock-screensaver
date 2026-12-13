@echo off
chcp 65001 >nul
setlocal
rem Установка заставки «Перекидные часы» в C:\Windows\System32

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo Нужны права администратора, запрашиваю...
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)

if not exist "%~dp0FlipClock.scr" (
    echo Файл FlipClock.scr не найден рядом с установщиком.
    pause
    exit /b 1
)

copy /y "%~dp0FlipClock.scr" "%SystemRoot%\System32\FlipClock.scr" >nul
if %errorlevel% neq 0 (
    echo Не удалось скопировать файл.
    pause
    exit /b 1
)

echo Заставка установлена. Сейчас откроется окно «Параметры экранной заставки»:
echo там выберите время простоя (поле «Интервал») и нажмите «Применить».
rundll32.exe desk.cpl,InstallScreenSaver %SystemRoot%\System32\FlipClock.scr
endlocal
