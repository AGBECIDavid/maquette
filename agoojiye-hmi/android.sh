#!/usr/bin/env bash
#
# L'interface sur une tablette Android.
#
#   ./android.sh infos              ce qu'est la tablette branchée (lecture seule)
#   ./android.sh installer X.apk    installe l'application et la lance
#   ./android.sh lancer             la lance
#   ./android.sh journal            suit ses messages (Ctrl+C pour arrêter)
#   ./android.sh capture [X.png]    photo de l'écran de la tablette
#   ./android.sh vehicule           envoie un faux véhicule, depuis ce PC
#   ./android.sh desinstaller       la retire (et ses réglages)
#
#   ./android.sh preparer           installe Qt pour Android et les outils Google
#   ./android.sh construire         fabrique l'.apk ici (après « preparer »)
#
# Pour essayer, « construire » est inutile : GitHub fabrique l'.apk à chaque
# poussée (onglet Actions → « Application Android » → Artifacts).
#
# La tablette doit être branchée en USB, débogage USB activé (ANDROID.md).

set -euo pipefail
cd "$(dirname "$0")"

APP_ID=com.agoojiye.hmi
ACTIVITY="$APP_ID/org.qtproject.qt.android.bindings.QtActivity"
QT_VERSION=6.5.3
NDK_VERSION=25.1.8937393
BUILD_TOOLS=33.0.2
ABIS="arm64-v8a;armeabi-v7a;x86_64"
QT_DIR="${AGOOJIYE_QT_DIR:-$HOME/Qt}"
SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
OUT=build-android

echec() { echo "ÉCHEC — $*" >&2; exit 1; }

tablette() {
    command -v adb >/dev/null || echec "adb absent : sudo apt install adb"
    case "$(adb get-state 2>&1 || true)" in
        *device*) [ "$(adb devices | grep -c 'device$')" -eq 1 ] && return ;;&
        *unauthorized*) echec "la tablette attend votre accord : acceptez « Autoriser le débogage USB » sur son écran." ;;
        *more\ than\ one*) echec "plusieurs appareils branchés : débranchez les autres, ou posez ANDROID_SERIAL=…" ;;
    esac
    [ -n "${ANDROID_SERIAL:-}" ] && return
    echec "aucune tablette trouvée : câble USB de données ? débogage USB activé ? (ANDROID.md)"
}
prop() { adb shell getprop "$1" | tr -d '\r'; }

infos() {
    tablette
    local abi abis sdk
    abi="$(prop ro.product.cpu.abi)"; abis="$(prop ro.product.cpu.abilist)"
    sdk="$(prop ro.build.version.sdk)"
    echo "Tablette   : $(prop ro.product.manufacturer) $(prop ro.product.model)"
    echo "Android    : $(prop ro.build.version.release) (API $sdk)"
    echo "Processeur : $abi — $(prop ro.board.platform) $(prop ro.hardware)"
    echo "Mémoire    : $(adb shell cat /proc/meminfo | awk '/MemTotal/{printf "%.1f Go", $2/1048576}')"
    echo "Écran      : $(adb shell wm size | tr -d '\r' | tail -1), $(adb shell wm density | tr -d '\r' | tail -1)"
    if adb shell pm list features | grep -q "android.hardware.location.gps"; then
        echo "GPS        : oui"
    else
        echo "GPS        : NON — la carte ne pourra pas suivre la navette"
    fi
    if adb shell pm list features | grep -q "android.hardware.usb.host"; then
        echo "USB hôte   : oui (un adaptateur CAN USB pourra s'y brancher)"
    else
        echo "USB hôte   : non"
    fi
    echo
    [ "$sdk" -ge 23 ] || echo "→ Android trop ancien : il faut Android 6 ou plus."
    case ",$abis," in
        *,x86_64,*) echo "→ Processeur Intel/AMD : l'application Android marche, et Linux serait possible aussi." ;;
        *,arm*)     echo "→ Processeur ARM : prendre l'application Android (branche feat/android)." ;;
        *)          echo "→ Processeur non prévu ($abis) : à voir avant d'aller plus loin." ;;
    esac
}

lancer() { tablette; adb shell am start -W -n "$ACTIVITY" | grep -E "Status|Error" || true; }

installer() {
    local apk="${1:-}"
    [ -n "$apk" ] || apk="$(ls -t $OUT/*.apk 2>/dev/null | head -1 || true)"
    [ -f "$apk" ] || echec "quel .apk ? ./android.sh installer chemin/vers/agoojiye-hmi.apk"
    tablette
    if ! adb install -r "$apk"; then
        echo >&2
        echo "Si le message parle de signature (UPDATE_INCOMPATIBLE), la version installée vient" >&2
        echo "d'ailleurs : ./android.sh desinstaller, puis recommencez." >&2
        exit 1
    fi
    lancer
    echo "Acceptez la localisation (« position exacte ») sur la tablette : c'est le GPS."
}

vehicule() {
    tablette
    # Le PC envoie les trames sur son port 7700, adb les porte par le câble USB
    # jusqu'au 127.0.0.1:7700 de la tablette. Rien ne passe par le réseau.
    adb forward tcp:7700 tcp:7700 >/dev/null
    echo "Faux véhicule envoyé à la tablette — Ctrl+C pour arrêter (« liaison perdue » 2 s après)."
    trap 'adb forward --remove tcp:7700 2>/dev/null || true' EXIT
    python3 tools/tablette/faux_vehicule.py "$@"
}

preparer() {
    command -v java >/dev/null || echec "Java 17 absent : sudo apt install openjdk-17-jdk"
    echo "== Qt $QT_VERSION pour Android ($QT_DIR, environ 3 Go)"
    [ -d .aqt ] || python3 -m venv .aqt
    .aqt/bin/pip -q install "aqtinstall==3.1.*"
    local pids=() p
    qt() { (cd .aqt && bin/aqt install-qt linux "$@" -O "$QT_DIR" >"log-$3" 2>&1 \
            || { tail -20 "log-$3" >&2; exit 1; }) & pids+=($!); }
    local mods=(-m qtmultimedia qtpositioning qtspeech)
    [ -d "$QT_DIR/$QT_VERSION/gcc_64" ] || qt desktop $QT_VERSION gcc_64 "${mods[@]}"
    for p in android_arm64_v8a android_armv7 android_x86_64; do
        [ -d "$QT_DIR/$QT_VERSION/$p" ] || qt android $QT_VERSION $p "${mods[@]}"
    done
    for p in "${pids[@]}"; do wait "$p" || echec "téléchargement de Qt"; done

    echo "== Outils Android ($SDK)"
    local mgr="$SDK/cmdline-tools/latest/bin/sdkmanager"
    if [ ! -x "$mgr" ]; then
        local tmp; tmp="$(mktemp -d)"
        curl -fL --progress-bar -o "$tmp/t.zip" \
            https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
        python3 -m zipfile -e "$tmp/t.zip" "$tmp"
        mkdir -p "$SDK/cmdline-tools"
        mv "$tmp/cmdline-tools" "$SDK/cmdline-tools/latest"
        chmod +x "$SDK"/cmdline-tools/latest/bin/*
        rm -rf "$tmp"
    fi
    # Les licences de Google s'affichent : c'est à vous de les accepter.
    "$mgr" --sdk_root="$SDK" "platform-tools" "platforms;android-33" \
        "build-tools;$BUILD_TOOLS" "ndk;$NDK_VERSION"
}

construire() {
    local qt="$QT_DIR/$QT_VERSION"
    [ -x "$qt/android_arm64_v8a/bin/qt-cmake" ] || echec "Qt pour Android absent : ./android.sh preparer"
    [ -d "$SDK/ndk/$NDK_VERSION" ] || echec "NDK $NDK_VERSION absent : ./android.sh preparer"
    # Qt prend d'office la plateforme la plus récente du SDK, même quand elle
    # est trop neuve pour lui (« failed to load include path android-36 »). On
    # lui donne une vue du SDK où il n'y a que les versions prévues.
    local view="$PWD/$OUT/sdk" d
    mkdir -p "$view/platforms" "$view/build-tools" "$view/ndk"
    ln -sfn "$SDK/platforms/android-33" "$view/platforms/android-33"
    ln -sfn "$SDK/build-tools/$BUILD_TOOLS" "$view/build-tools/$BUILD_TOOLS"
    ln -sfn "$SDK/ndk/$NDK_VERSION" "$view/ndk/$NDK_VERSION"
    for d in platform-tools cmdline-tools licenses; do
        [ -e "$SDK/$d" ] && ln -sfn "$SDK/$d" "$view/$d"
    done
    export ANDROID_SDK_ROOT="$view" ANDROID_HOME="$view" ANDROID_NDK_ROOT="$view/ndk/$NDK_VERSION"
    "$qt/android_arm64_v8a/bin/qt-cmake" -S . -B $OUT -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DQT_HOST_PATH="$qt/gcc_64" \
        -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
        -DQT_ANDROID_ABIS="$ABIS"
    cmake --build $OUT --target apk

    # Signature. Avec AGOOJIYE_KEYSTORE (+ AGOOJIYE_KEYSTORE_PASS, alias
    # « agoojiye ») : la vôtre. Sinon une clé d'essai : l'.apk s'installe, mais
    # ne doit pas être distribué.
    local raw ks pass alias tools="$SDK/build-tools/$BUILD_TOOLS"
    raw="$(find $OUT/android-build/build/outputs/apk -name '*.apk' -printf '%T@ %p\n' | sort -rn | head -1 | cut -d' ' -f2-)"
    [ -f "$raw" ] || echec "aucun .apk produit"
    if [ -n "${AGOOJIYE_KEYSTORE:-}" ]; then
        ks="$AGOOJIYE_KEYSTORE"; alias=agoojiye
        export KS_PASS="${AGOOJIYE_KEYSTORE_PASS:?mot de passe de la clé}"
    else
        ks="$HOME/.android/agoojiye-essai.keystore"; alias=essai; export KS_PASS=android
        if [ ! -f "$ks" ]; then
            mkdir -p "$(dirname "$ks")"
            keytool -genkeypair -keystore "$ks" -alias essai -storepass android -keypass android \
                -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=AGOOJIYE essai" 2>/dev/null
        fi
    fi
    local apk="$OUT/agoojiye-hmi.apk"
    rm -f "$apk"
    "$tools/zipalign" -p 4 "$raw" "$apk"
    "$tools/apksigner" sign --ks "$ks" --ks-key-alias "$alias" --ks-pass env:KS_PASS "$apk"
    "$tools/apksigner" verify "$apk"
    "$tools/aapt" dump badging "$apk" | grep -E "^package|^sdkVersion|^native-code|^uses-permission"
    ls -l "$apk"
}

case "${1:-}" in
    infos) infos ;;
    installer) installer "${2:-}" ;;
    lancer) lancer ;;
    journal) tablette; adb logcat -v time | grep --line-buffered -E "AGOOJIYE|agoojiye|AndroidRuntime" ;;
    capture) tablette; adb exec-out screencap -p > "${2:-tablette.png}"; echo "${2:-tablette.png}" ;;
    vehicule) shift; vehicule "$@" ;;
    desinstaller) tablette; adb uninstall $APP_ID ;;
    preparer) preparer ;;
    construire) construire ;;
    -h|--help|"") sed -n '2,21p' "$0" | sed 's/^# \?//' ;;
    *) echo "Inconnu : $1 (voir --help)" >&2; exit 2 ;;
esac
