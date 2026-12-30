#!/bin/bash
# Проверка на подключённом устройстве или эмуляторе: smoke.sh ui|idle FlipClock.apk папка-для-снимков
# ui: экраны и настройки; idle: ждёт 5 минут, пока заставка включится сама
set -eu
PART=$1 APK=$2 OUT=$3 P=com.artezweb.flipclock
mkdir -p "$OUT"
sh() { adb shell "$@"; }
shot() { adb exec-out screencap -p > "$OUT/$1.png"; }
# у экрана настроек нажимаем на элемент по тексту
tap() {
  sh uiautomator dump /sdcard/ui.xml >/dev/null
  local xy
  xy=$(sh cat /sdcard/ui.xml | tr '>' '\n' | grep -F "text=\"$1" | head -1 |
    sed -E 's/.*bounds="\[([0-9]+),([0-9]+)\]\[([0-9]+),([0-9]+)\]".*/\1 \2 \3 \4/' | awk '{print int(($1+$3)/2), int(($2+$4)/2)}')
  [ -n "$xy" ] || { echo "нет элемента: $1"; shot "missing"; exit 1; }
  sh input tap $xy; sleep 2
}

adb logcat -c
adb install -r "$APK"
sh input keyevent KEYCODE_WAKEUP
no_crash() {
  adb logcat -d -s AndroidRuntime:E | tee "$OUT/crash.txt"
  ! grep -q $P "$OUT/crash.txt"
}

if [ "$PART" = ui ]; then
echo "== настройки"
sh am start -W -n $P/.SettingsActivity; sleep 3; shot settings
echo "== без разрешения adb"
tap "Сделать FlipClock"; shot no-permission; sh input keyevent KEYCODE_BACK; sleep 1; sh dumpsys activity activities | grep -m1 -i resumed
echo "== с разрешением adb"
sh pm grant $P android.permission.WRITE_SECURE_SETTINGS
sh appops set $P WRITE_SETTINGS allow
sh am start -W -n $P/.SettingsActivity; sleep 2
tap "Сделать FlipClock"; shot dream-on
sh settings get secure screensaver_components | grep "$P/"
sh settings put system screen_off_timeout 600000
sh am start -S -W -n $P/.SettingsActivity; sleep 2
tap "10 мин"; tap "5 мин"
[ "$(sh settings get system screen_off_timeout | tr -d '\r')" = 300000 ]; echo "5 минут записаны"
echo "== часы"
sh am start -W -n $P/.ClockActivity; sleep 6; shot clock
sh input keyevent KEYCODE_DPAD_CENTER; sleep 1; shot clock-button
sh input keyevent KEYCODE_BACK; sleep 1
echo "== секунды и перелистывание"
sh am start -S -W -n $P/.SettingsActivity; sleep 2; shot settings-5
tap "нет"; tap "маленькая плитка"
sh am start -W -n $P/.ClockActivity; sleep 6
for i in 1 2 3 4 5 6; do shot flip-$i; done
no_crash
exit
fi

sh pm grant $P android.permission.WRITE_SECURE_SETTINGS
sh settings put secure screensaver_enabled 1
sh settings put secure screensaver_activate_on_sleep 1
sh settings put secure screensaver_components $P/.FlipDream
sh settings put system screen_off_timeout 300000
echo "== простой 5 минут"
sh svc power stayon false
sh input keyevent KEYCODE_HOME
for i in $(seq 1 24); do
  sleep 15
  sh dumpsys dreams > "$OUT/dreams.txt"; sh dumpsys power | grep -m1 mWakefulness= | tee "$OUT/wake.txt"
  if grep -q Dreaming "$OUT/wake.txt"; then echo "заставка включилась через ~$((i*15)) с"; break; fi
done
shot dream
cat "$OUT/dreams.txt"
no_crash
grep -q Dreaming "$OUT/wake.txt"
grep -q "$P" "$OUT/dreams.txt"
