#!/usr/bin/env bash
# PokéHub Emu: Gradle mit dem JDK 21 aus Android Studio starten (wie die CI; das installierte JDK 23 passt nicht sicher).
# Aufruf aus Git Bash:  scripts/gradle.sh :app:assembleGitHubProdDebug
set -e
cd "$(dirname "$0")/.."
STUDIO="${ANDROID_STUDIO:-/c/Program Files/Android/Android Studio}"
if [ ! -x "$STUDIO/jbr/bin/java.exe" ]; then
    echo "Android Studio nicht gefunden unter: $STUDIO (Variable ANDROID_STUDIO setzen)" >&2
    exit 1
fi
export JAVA_HOME="$(cygpath -w "$STUDIO/jbr")"
exec ./gradlew.bat "$@"
