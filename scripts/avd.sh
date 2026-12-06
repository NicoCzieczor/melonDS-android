#!/usr/bin/env bash
# PokéHub Emu: kleine Helfer für den Android-Emulator (AVD) bzw. ein per USB verbundenes Gerät.
#   scripts/avd.sh shot <datei.png>      Bildschirmfoto
#   scripts/avd.sh tap <x> <y>           Tippen (Pixel des Geräts, siehe Foto)
#   scripts/avd.sh log                   PokéHub-Log live (logcat, Tag PokeHub)
#   scripts/avd.sh install [apk]         Debug-APK installieren (Standard: gitHubProd/debug)
#   scripts/avd.sh adb <argumente…>      beliebiger adb-Befehl
set -e
cd "$(dirname "$0")/.."
# Git Bash würde Android-Pfade wie /sdcard/… sonst in Windows-Pfade umschreiben
export MSYS_NO_PATHCONV=1
SDK="${ANDROID_SDK_ROOT:-$(cygpath -u "$LOCALAPPDATA")/Android/Sdk}"
ADB="$SDK/platform-tools/adb.exe"
if [ ! -x "$ADB" ]; then
    echo "adb nicht gefunden unter: $ADB (Android SDK installiert?)" >&2
    exit 1
fi

cmd="$1"; shift || true
case "$cmd" in
    shot)    "$ADB" exec-out screencap -p > "${1:?Datei fehlt}" ;;
    tap)     "$ADB" shell input tap "${1:?x fehlt}" "${2:?y fehlt}" ;;
    log)     "$ADB" logcat -s PokeHub:V ;;
    install) "$ADB" install -r "${1:-app/build/outputs/apk/gitHubProd/debug/app-gitHub-prod-debug.apk}" ;;
    adb)     "$ADB" "$@" ;;
    *)       sed -n '2,8p' "$0"; exit 1 ;;
esac
