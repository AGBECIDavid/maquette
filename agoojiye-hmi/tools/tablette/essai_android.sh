#!/usr/bin/env bash
# Essai de l'.apk sur l'appareil Android branché (émulateur de la recette, ou
# vraie tablette) : l'application démarre, trouve la carte, prend le GPS,
# affiche un véhicule qui parle, et le déclare perdu quand il se tait.
#
#   essai_android.sh agoojiye-hmi.apk dossier-des-captures
#
# Sur l'émulateur, la position est posée par `adb emu geo fix`.
# Pas de pipefail : « adb logcat | grep -q » coupe le tube dès la première
# ligne trouvée, ce qui passerait pour un échec.
set -u
APK="$1"; SHOTS="$2"; mkdir -p "$SHOTS"
HERE="$(cd "$(dirname "$0")" && pwd)"
APP=com.agoojiye.hmi
fail() {
    echo "ÉCHEC — $*"
    adb exec-out screencap -p > "$SHOTS/echec.png"
    adb logcat -d | grep -E "AGOOJIYE|agoojiye|AndroidRuntime|DEBUG  |libc  |qt\." | tail -80
    exit 1
}
log() { adb logcat -d | grep "AGOOJIYE|"; }
# attendre <secondes> <motif> : une ligne d'état portant ce motif
attendre() {
    local end=$((SECONDS + $1))
    while [ $SECONDS -lt $end ]; do
        log | tail -1 | grep -q "$2" && return 0
        sleep 1
    done
    return 1
}
shot() { sleep 1; adb exec-out screencap -p > "$SHOTS/$1.png"; }

adb install -r -g "$APK" || fail "installation refusée"       # -g : autorisations accordées
adb logcat -c
adb shell am start -W -n $APP/org.qtproject.qt.android.bindings.QtActivity
attendre 90 "carte=chargee.*demarrage=0" || fail "l'application n'arrive pas à l'accueil"
log | tail -1 | grep -q "liaison=absent|vitesse=- -" || fail "des valeurs sans véhicule : $(log | tail -1)"
shot 1-accueil-sans-vehicule

if adb emu avd name >/dev/null 2>&1; then
    for i in $(seq 1 20); do                                    # vers le sud, entrée nord
        adb emu geo fix 2.26039 "$(python3 -c "print(6.61241 - $i * 0.00005)")" >/dev/null
        sleep 1
        log | tail -1 | grep -q "gps=1" && [ "$i" -gt 5 ] && break
    done
    log | grep -q "gps=1|position=ok" || fail "la position d'Android n'arrive pas à la carte"
    echo "GPS : ok"
fi

adb forward tcp:7700 tcp:7700
python3 "$HERE/faux_vehicule.py" --duree 25 &
VEH=$!
attendre 15 "liaison=ok|vitesse=[0-9]" || { kill $VEH; fail "les trames du véhicule n'arrivent pas"; }
echo "Véhicule : ok"
shot 2-accueil-avec-vehicule
# Barre du bas : 1600 × (900 à 1000), centrée. Appuis en fraction de l'écran.
read -r W H < <(adb shell dumpsys window displays | tr -d '\r' | sed -n 's/.*cur=\([0-9]*\)x\([0-9]*\).*/\1 \2/p' | head -1)
bar() { python3 -c "
W,H=$W,$H; h=max(900,min(1000,1600*H/W)); s=min(W/1600,H/h)
print(int(W/2+($1-800)*s), int(H/2+(h-39-h/2)*s))"; }
for t in "515 nav 3-carte" "668 veh 4-vehicule" "1070 media 5-media"; do
    set -- $t
    adb shell input tap $(bar "$1")
    attendre 10 "ecran=$2|" || { kill $VEH; fail "l'appui n'ouvre pas « $2 »"; }
    shot "$3"
done
echo "Tactile : ok"
adb shell input keyevent KEYCODE_BACK
attendre 10 "ecran=dash|" || fail "« retour » ne ramène pas à l'accueil"
[ -n "$(adb shell pidof $APP)" ] || fail "« retour » a fermé l'application"
echo "Retour : ok"
attendre 40 "liaison=lost|vitesse=- -" || fail "véhicule muet, valeurs gardées à l'écran"
wait $VEH
shot 6-liaison-perdue
adb shell dumpsys window windows | grep -A25 "$APP/" | grep -q "KEEP_SCREEN_ON" || fail "l'écran peut s'éteindre"
adb logcat -d | grep -q "FATAL EXCEPTION\|Fatal signal" && fail "plantage dans le journal"
log | tail -1
echo "OK — l'application marche sur $(adb shell getprop ro.product.model | tr -d '\r'), Android $(adb shell getprop ro.build.version.release | tr -d '\r'), ${W}x${H}."
