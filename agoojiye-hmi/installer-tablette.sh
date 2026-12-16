#!/usr/bin/env bash
#
# Installe AGOOJIYE sur la tablette (Linux : Ubuntu, Debian, Kali).
#
#   ./installer-tablette.sh               teste, construit, installe, lance au démarrage
#   ./installer-tablette.sh --sans-tests  saute ./test.sh (plus rapide, moins sûr)
#   ./installer-tablette.sh --verifier    vérifie seulement une installation existante
#   ./installer-tablette.sh --desinstaller
#
# À lancer en utilisateur normal, celui qui ouvre la session sur la tablette :
# le script demande sudo pour ce qui touche au système (paquets, /opt, gpsd).
#
# Ce qu'il fait, dans l'ordre :
#   1. installe les paquets (Qt 6, gpsd) ;
#   2. lance ./test.sh, qui construit et vérifie aussi la version de production ;
#   3. copie la version de production dans /opt/agoojiye-hmi ;
#   4. règle gpsd pour lire le GPS (USB, série ou intégré) ;
#   5. lance l'interface à l'ouverture de session, en plein écran ;
#   6. empêche l'écran de se mettre en veille ;
#   7. vérifie le tout (--diagnostic, GPS).

set -euo pipefail
cd "$(dirname "$0")"

PREFIX=/opt/agoojiye-hmi
APP="$PREFIX/agoojiye-hmi"
TESTS=1
MODE=installer

for arg in "$@"; do
    case "$arg" in
        --sans-tests) TESTS=0 ;;
        --verifier) MODE=verifier ;;
        --desinstaller) MODE=desinstaller ;;
        -h|--help) sed -n '2,22p' "$0" | sed 's/^# \?//'; exit 0 ;;
        *) echo "Argument inconnu : $arg (voir --help)" >&2; exit 2 ;;
    esac
done

etape() { echo; echo "== $*"; }
ok() { echo "   ok — $*"; }
attention() { echo "   ATTENTION — $*"; }
echec() { echo; echo "ÉCHEC — $*" >&2; exit 1; }

if [ "$(id -u)" -eq 0 ] && [ -z "${SUDO_USER:-}" ]; then
    echec "lancez ce script avec votre compte habituel, pas en root : il règle votre session."
fi
USER_NAME="${SUDO_USER:-$USER}"
USER_HOME="$(getent passwd "$USER_NAME" | cut -d: -f6)"
AUTOSTART="$USER_HOME/.config/autostart/agoojiye-hmi.desktop"
SUDO=sudo
[ "$(id -u)" -eq 0 ] && SUDO=""

# ---------------------------------------------------------------------------
verifier() {
    etape "Vérification"
    [ -x "$APP" ] || echec "$APP absent : l'installation n'a pas été faite."
    local diag
    diag="$(QT_QPA_PLATFORM=offscreen "$APP" --diagnostic 2>/dev/null)" || true
    echo "   $diag"
    echo "$diag" | grep -q "construction=production" || echec "le binaire installé n'est pas la version de production."
    echo "$diag" | grep -q "donnees=reelles" || echec "le binaire installé n'est pas en données réelles."
    echo "$diag" | grep -q "carte=chargee" || echec "la carte ne se charge pas."
    ok "version de production, données réelles, carte chargée"

    if [ -f "$AUTOSTART" ]; then ok "lancement à l'ouverture de session"; else attention "pas de lancement automatique ($AUTOSTART absent)"; fi

    if command -v gpspipe >/dev/null; then
        if timeout 8 gpspipe -w -n 12 2>/dev/null | grep -q '"class":"TPV".*"mode":[23]'; then
            ok "GPS : position reçue"
        elif timeout 4 gpspipe -w -n 3 2>/dev/null | grep -q '"class"'; then
            attention "gpsd répond mais pas de position : récepteur sans satellites (essayez dehors) ou pas de récepteur"
        else
            attention "gpsd ne répond pas : la carte affichera « recherche GPS » (voir TABLETTE.md)"
        fi
    fi
}

desinstaller() {
    etape "Désinstallation"
    rm -f "$AUTOSTART"
    $SUDO rm -rf "$PREFIX"
    ok "interface retirée (les paquets Qt et gpsd sont laissés en place)"
}

case "$MODE" in
    verifier) verifier; exit 0 ;;
    desinstaller) desinstaller; exit 0 ;;
esac

# ---- 1. paquets --------------------------------------------------------------
etape "1. Paquets"
if ! grep -qiE '^(ID|ID_LIKE)=.*(debian|ubuntu)' /etc/os-release 2>/dev/null; then
    attention "système non reconnu comme Debian/Ubuntu : installez les paquets à la main (voir TABLETTE.md)"
else
    $SUDO apt-get update -q
    $SUDO apt-get install -y -q build-essential cmake python3 \
        qt6-base-dev qt6-declarative-dev qt6-multimedia-dev \
        qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-shapes \
        qml6-module-qtquick-window qml6-module-qtquick-layouts qml6-module-qtquick-templates \
        qml6-module-qtqml-workerscript qml6-module-qtmultimedia \
        gpsd gpsd-clients speech-dispatcher
    ok "Qt 6, gpsd et la synthèse vocale installés"
fi

# ---- 2. tests et construction ------------------------------------------------
etape "2. Tests et construction de production"
if [ "$TESTS" -eq 1 ]; then
    ./test.sh || echec "les tests ne passent pas sur cette tablette : rien n'a été installé."
    ok "tous les tests passent sur cette tablette"
else
    attention "tests sautés (--sans-tests)"
    cmake -S . -B build-production -DCMAKE_BUILD_TYPE=Release -DAGOOJIYE_PRODUCTION=ON -DAGOOJIYE_TESTS=OFF >/dev/null
    cmake --build build-production -j"$(nproc)" >/dev/null
fi
[ -x build-production/agoojiye-hmi ] || echec "build-production/agoojiye-hmi introuvable."

# ---- 3. copie ------------------------------------------------------------------
etape "3. Installation dans $PREFIX"
# Fermer une interface déjà lancée, sinon le binaire est « occupé ».
pkill -x agoojiye-hmi 2>/dev/null || true
$SUDO install -d "$PREFIX"
$SUDO install -m 755 build-production/agoojiye-hmi "$APP"
$SUDO install -m 644 TABLETTE.md "$PREFIX/TABLETTE.md"
$SUDO install -d "$PREFIX/outils"
$SUDO install -m 755 tools/tablette/faux_vehicule.py tools/tablette/faux_gpsd.py "$PREFIX/outils/"
ok "$APP"

# ---- 4. GPS --------------------------------------------------------------------
etape "4. GPS (gpsd)"
# gpsd trouve seul les récepteurs USB (USBAUTO). Un GPS intégré à la tablette
# apparaît souvent comme /dev/gnss0 (noyau récent) ou un port série : on le
# lui donne s'il existe.
DEVICES=""
for d in /dev/gnss0 /dev/ttyACM0 /dev/ttyUSB0; do
    [ -e "$d" ] && { DEVICES="$d"; break; }
done
if [ -f /etc/default/gpsd ]; then
    $SUDO sed -i 's/^USBAUTO=.*/USBAUTO="true"/' /etc/default/gpsd
    grep -q '^GPSD_OPTIONS=' /etc/default/gpsd \
        && $SUDO sed -i 's/^GPSD_OPTIONS=.*/GPSD_OPTIONS="-n"/' /etc/default/gpsd
    if [ -n "$DEVICES" ]; then
        $SUDO sed -i "s|^DEVICES=.*|DEVICES=\"$DEVICES\"|" /etc/default/gpsd
        ok "récepteur trouvé : $DEVICES"
    else
        attention "aucun récepteur trouvé pour l'instant ; un GPS USB branché plus tard sera pris tout seul"
    fi
fi
if command -v systemctl >/dev/null && [ -d /run/systemd/system ]; then
    $SUDO systemctl enable gpsd.socket gpsd.service >/dev/null 2>&1 || true
    $SUDO systemctl restart gpsd.socket gpsd.service >/dev/null 2>&1 || true
    ok "gpsd démarre avec la tablette"
else
    attention "systemd absent : démarrez gpsd vous-même"
fi

# ---- 5. lancement automatique ---------------------------------------------------
etape "5. Lancement à l'ouverture de session"
install -d "$(dirname "$AUTOSTART")"
cat > "$AUTOSTART" <<EOF
[Desktop Entry]
Type=Application
Name=AGOOJIYE
Comment=Interface de la navette
Exec=$APP
X-GNOME-Autostart-enabled=true
Terminal=false
EOF
[ -n "${SUDO_USER:-}" ] && chown "$USER_NAME" "$AUTOSTART"
ok "$AUTOSTART"

# ---- 6. veille de l'écran -------------------------------------------------------
etape "6. Veille de l'écran"
if command -v gsettings >/dev/null && [ -n "${DBUS_SESSION_BUS_ADDRESS:-}" ]; then
    gsettings set org.gnome.desktop.session idle-delay 0 2>/dev/null || true
    gsettings set org.gnome.desktop.screensaver lock-enabled false 2>/dev/null || true
    gsettings set org.gnome.settings-daemon.plugins.power sleep-inactive-ac-type 'nothing' 2>/dev/null || true
    ok "l'écran ne s'éteint plus et ne se verrouille plus"
else
    attention "réglez la veille à la main (Paramètres → Énergie) : l'écran de la navette doit rester allumé"
fi

# ---- 7. vérification -------------------------------------------------------------
verifier

echo
echo "Installation terminée. L'interface se lancera à la prochaine ouverture de session."
echo "Pour la lancer tout de suite :  $APP &"
