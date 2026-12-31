#!/bin/sh
# Сборка в Linux (mingw-w64). В Windows можно собрать через MSYS2 теми же командами.
set -e
cd "$(dirname "$0")"
x86_64-w64-mingw32-windres pomodoro.rc -O coff -o res.o
x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -municode -mwindows -static -s \
  pomodoro.c res.o -o ../dist/FlipPomodoro-Windows.exe \
  -lcomctl32 -lgdi32 -luser32 -lshell32 -ladvapi32 -lgdiplus -lcomdlg32 -ldwmapi -lwinmm -lole32 -luuid
