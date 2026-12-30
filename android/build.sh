#!/bin/sh
# Сборка FlipClock.apk без Android Studio (Ubuntu/Debian):
#   sudo apt install default-jdk aapt apksigner zipalign dalvik-exchange
# Нужен android.jar (API 34). Если Android SDK уже стоит:
#   ANDROID_JAR=$ANDROID_HOME/platforms/android-34/android.jar ./build.sh
# Иначе он один раз скачивается с Maven Central (138 МБ, сборка Robolectric).
#
# Подпись: KEYSTORE=файл KEYSTORE_PASS=пароль. Без них создаётся временный ключ.
# Обновление ставится поверх старой версии, только если ключ тот же.
set -e
cd "$(dirname "$0")"
OUT=build
rm -rf "$OUT/gen" "$OUT/classes" "$OUT/apk"
mkdir -p "$OUT/gen" "$OUT/classes" "$OUT/apk"

if [ -z "$ANDROID_JAR" ]; then
  ANDROID_JAR=$OUT/android-all-14.jar
  V=14-robolectric-10818077
  [ -f "$ANDROID_JAR" ] || {
    curl -fL -o "$ANDROID_JAR.part" "https://repo1.maven.org/maven2/org/robolectric/android-all/$V/android-all-$V.jar"
    mv "$ANDROID_JAR.part" "$ANDROID_JAR"
  }
fi
if [ -z "$KEYSTORE" ]; then
  KEYSTORE=$OUT/debug.jks KEYSTORE_PASS=android
  [ -f "$KEYSTORE" ] || keytool -genkeypair -keystore "$KEYSTORE" -storepass "$KEYSTORE_PASS" \
    -alias flipclock -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=FlipClock debug"
fi
export KEYSTORE_PASS

aapt package -f -m -J "$OUT/gen" -M AndroidManifest.xml -S res -A assets -I "$ANDROID_JAR" -F "$OUT/apk/raw.apk"
javac -Xlint:-options -encoding UTF-8 --release 8 -classpath "$ANDROID_JAR" \
  -d "$OUT/classes" $(find src "$OUT/gen" -name '*.java')
dalvik-exchange --dex --min-sdk-version=23 --output="$OUT/apk/classes.dex" "$OUT/classes"
(cd "$OUT/apk" && aapt add raw.apk classes.dex >/dev/null)
zipalign -f 4 "$OUT/apk/raw.apk" "$OUT/apk/aligned.apk"
apksigner sign --ks "$KEYSTORE" --ks-key-alias flipclock --ks-pass env:KEYSTORE_PASS \
  --min-sdk-version 23 --out FlipClock.apk "$OUT/apk/aligned.apk"
rm -f FlipClock.apk.idsig
echo "Готово: android/FlipClock.apk"
