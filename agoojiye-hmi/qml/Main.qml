import QtQuick
import QtQuick.Window
import AgoojiyeHMI

Window {
    id: appWindow
    visible: true
    width: 1600
    height: 900
    color: "#01030a"
    title: "AGOOJIYE HMI"
    // Sur la tablette, l'interface occupe tout l'écran ; la démonstration
    // reste une fenêtre qu'on peut déplacer sur un PC.
    visibility: agoojiyeDemo ? Window.AutomaticVisibility : Window.FullScreen
    // Sans gestionnaire de fenêtres (session kiosque), « plein écran » ne fait
    // rien : on prend alors l'écran nous-mêmes.
    Component.onCompleted: {
        if (!agoojiyeDemo && !agoojiyeAndroid && screen) {
            x = screen.virtualX
            y = screen.virtualY
            width = screen.width
            height = screen.height
        }
    }

    // Le geste ou le bouton « retour » d'Android demande à fermer la fenêtre.
    // Sur la tablette d'une navette, il ramène à l'accueil : l'interface ne
    // doit pas disparaître parce qu'un doigt a glissé sur le bord.
    onClosing: function (close) {
        if (agoojiyeAndroid) {
            close.accepted = false
            if (!AppState.booting)
                AppState.go("dash")
        }
    }

    // ---- adaptation à l'écran ----------------------------------------------
    // Les écrans sont dessinés pour 1600 × 900. Sur un autre écran, on garde
    // ce plan et on l'agrandit ou le réduit d'un seul bloc — les textes, les
    // marges et les zones d'appui gardent leurs proportions. Un écran plus
    // haut (16:10, la plupart des tablettes) reçoit jusqu'à 100 lignes de plus
    // au lieu de bandes noires ; au-delà, l'image est centrée.
    readonly property real designWidth: 1600
    readonly property real designHeight:
        Math.max(900, Math.min(1000, designWidth * height / Math.max(1, width)))
    readonly property real uiScale: Math.min(width / designWidth, height / designHeight)

    // Un singleton QML n'existe qu'au premier accès. Le nommer ici démarre la
    // source de données ; c'est aussi le seul endroit à changer pour brancher
    // une vraie source à la place du simulateur.
    readonly property bool dataSourceRunning: VehicleSimulator.running

    // ---- branchement de l'assistant vocal ---------------------------------
    // La logique (VoiceCommands, Assistant) ne connaît aucun périphérique. C'est
    // ici, et seulement ici, qu'elle est reliée à l'oreille et à la voix :
    //
    //   VoiceListener ──heard──► Assistant ──said──────► VoiceAnnouncer
    //                                 │                        ▲
    //                                 └──► VoiceCommands ──replied
    //
    // Remplacer le micro ou la synthèse ne touche donc qu'à ce bloc.
    Connections {
        target: VoiceListener
        function onHeard(text) { Assistant.hear(text) }
    }
    Connections {
        target: VoiceCommands
        function onReplied(text) {
            if (VoiceCommands.speakReplies)
                VoiceAnnouncer.speak(text)
        }
    }
    Connections {
        target: Assistant
        function onSaid(text) {
            if (VoiceCommands.speakReplies)
                VoiceAnnouncer.speak(text)
        }
        // Une alerte critique coupe ce qui se dit ; les autres attendent.
        function onAlerted(text, urgent) {
            if (!VoiceCommands.speakReplies)
                return
            if (urgent)
                VoiceAnnouncer.interrupt(text)
            else
                VoiceAnnouncer.speak(text)
        }
    }
    // La conversation reste ouverte un moment après chaque réponse *dite*, pas
    // après chaque réponse calculée : une phrase longue ne doit pas manger le
    // temps laissé pour répondre.
    Connections {
        target: VoiceAnnouncer
        function onSpeakingChanged() {
            if (!VoiceAnnouncer.speaking)
                Assistant.keepAwake()
        }
    }
    // Sourd pendant qu'il parle : sinon l'assistant s'entendrait dans les
    // haut-parleurs et se répondrait.
    //
    // Et encore un instant après : le moteur de synthèse annonce « fini » quand
    // il a rendu le son, pas quand les haut-parleurs se sont tus. Sans ce
    // délai, la fin de sa propre phrase (et son écho dans l'habitacle) rouvre
    // l'écoute et peut être prise pour une demande.
    Binding {
        target: VoiceListener
        property: "muted"
        value: VoiceAnnouncer.speaking || echoTail.running
    }
    Timer { id: echoTail; interval: 700 }
    Connections {
        target: VoiceAnnouncer
        function onSpeakingChanged() {
            if (!VoiceAnnouncer.speaking)
                echoTail.restart()
        }
    }

    // ---- branchement de la navigation ------------------------------------
    // Même principe que la voix : Navigation ne lit aucun capteur. Elle reçoit
    // la position et la vitesse de VehicleData — que le GPS réel ou le
    // simulateur les y aient écrites — et rend au simulateur le chemin à
    // suivre et la vitesse conseillée.
    //
    //   VehicleData ──position, vitesse──► Navigation ──chemin──► VehicleSimulator
    //                                          └──consignes──► VoiceAnnouncer
    Binding { target: Navigation; property: "gpsLatitude"; value: VehicleData.latitude }
    Binding { target: Navigation; property: "gpsLongitude"; value: VehicleData.longitude }
    Binding { target: Navigation; property: "gpsHeading"; value: VehicleData.heading }
    Binding { target: Navigation; property: "gpsFix"; value: VehicleData.gpsFix }
    // La vitesse sert à estimer la position quand le GPS se tait. Celle du
    // véhicule d'abord ; sans véhicule relié, celle du GPS ; sinon zéro — la
    // position reste où elle est plutôt que de glisser au hasard.
    Binding {
        target: Navigation; property: "vehicleSpeed"
        value: VehicleData.linked ? VehicleData.speed : Math.max(0, VehicleData.gpsSpeed)
    }
    Binding { target: VehicleSimulator; property: "path"; value: Navigation.drivePath }
    Binding { target: VehicleSimulator; property: "pathLoopFrom"; value: Navigation.drivePathLoopFrom }
    Binding { target: VehicleSimulator; property: "pathVersion"; value: Navigation.drivePathVersion }
    Binding { target: VehicleSimulator; property: "advisedSpeed"; value: Navigation.advisedSpeed }
    // L'annonce « prochain arrêt » de l'assistant dit la destination en cours.
    Binding {
        target: VehicleData; property: "nextStop"; value: Navigation.destinationName
        when: Navigation.state === "guiding"
    }
    Connections {
        target: Navigation
        function onAnnounce(text) {
            if (VoiceCommands.speakReplies && Navigation.voiceGuidance)
                VoiceAnnouncer.speak(text)
        }
    }

    Item {
        id: canvas
        width: appWindow.designWidth
        height: appWindow.designHeight
        anchors.centerIn: parent
        scale: appWindow.uiScale

        Rectangle {
            id: frame
            anchors.fill: parent
            radius: agoojiyeDemo ? 30 : 0
            color: "#02040a"
            border.width: 1
            border.color: Theme.frameBorder
            clip: true

            gradient: Gradient {
                GradientStop { position: 0.0; color: Theme.frameBgTop }
                GradientStop { position: 0.55; color: Theme.frameBgMid }
                GradientStop { position: 1.0; color: Theme.frameBgBottom }
            }

            // Les deux barres se déploient au lieu d'apparaître d'un coup : la
            // sortie de la séquence de démarrage devient un enchaînement et non une
            // coupure. Leur hauteur animée pilote celle de la zone de contenu, donc
            // tout glisse ensemble.
            Column {
                anchors.fill: parent

                StatusBar {
                    id: statusBar
                    width: parent.width
                    height: AppState.showStatusBar ? 66 : 0
                    opacity: AppState.showStatusBar ? 1 : 0
                    visible: height > 0
                    Behavior on height { NumberAnimation { duration: 520; easing.type: Easing.OutCubic } }
                    Behavior on opacity { NumberAnimation { duration: 520; easing.type: Easing.OutCubic } }
                }

                // Le bandeau d'alerte prend sa place dans la colonne plutôt que de
                // se poser par-dessus : recouvrir un titre ou une commande au
                // moment précis où le conducteur la cherchait est pire que de
                // décaler l'écran de quelques dizaines de pixels.
                AlertBanner {
                    id: alertBanner
                    width: parent.width
                    visible: !AppState.booting && height > 0
                }

                Item {
                    id: content
                    width: parent.width
                    height: parent.height - statusBar.height - alertBanner.height - bottomNav.height

                    // Les écrans entrent en fondu et en léger glissement vers le
                    // haut quand la séquence de démarrage rend la main.
                    Item {
                        id: screens
                        width: parent.width
                        height: parent.height
                        opacity: AppState.booting ? 0 : 1
                        y: AppState.booting ? 30 : 0
                        visible: opacity > 0
                        Behavior on opacity { NumberAnimation { duration: 620; easing.type: Easing.OutCubic } }
                        Behavior on y { NumberAnimation { duration: 620; easing.type: Easing.OutCubic } }

                        DashboardScreen { anchors.fill: parent; visible: AppState.screen === "dash" }
                        MenuScreen { anchors.fill: parent; visible: AppState.screen === "menu" }
                        VehiculeScreen { anchors.fill: parent; visible: AppState.screen === "veh" }
                        NavigationScreen { anchors.fill: parent; visible: AppState.screen === "nav" }
                        MediaScreen { anchors.fill: parent; visible: AppState.screen === "media" }
                        MediaNowScreen { anchors.fill: parent; visible: AppState.screen === "mediaNow" }
                        AdasScreen { anchors.fill: parent; visible: AppState.screen === "adas" }
                        ConduiteScreen { anchors.fill: parent; visible: AppState.screen === "conduite" }
                        PhoneScreen { anchors.fill: parent; visible: AppState.screen === "phone" }
                        EntretienScreen { anchors.fill: parent; visible: AppState.screen === "entretien" }
                        SettingsScreen { anchors.fill: parent; visible: AppState.screen === "parametres" }
                    }
                }

                BottomNav {
                    id: bottomNav
                    width: parent.width
                    height: AppState.showNavBar ? 78 : 0
                    opacity: AppState.showNavBar ? 1 : 0
                    visible: height > 0
                    Behavior on height { NumberAnimation { duration: 520; easing.type: Easing.OutCubic } }
                    Behavior on opacity { NumberAnimation { duration: 520; easing.type: Easing.OutCubic } }
                }
            }

            // Conversation en cours, par-dessus l'écran ouvert. Masquée sur la page
            // de l'assistant, qui montre déjà tout le fil.
            AssistantBubble {
                z: 4
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: bottomNav.height + 16
                readonly property bool onConsole: AppState.screen === "parametres"
                                                  && AppState.section("parametres") === 5
                readonly property bool live: Assistant.awake || Assistant.thinking || Assistant.alerting
                                             || (VoiceAnnouncer.speaking && Assistant.dialog.length > 0)
                visible: opacity > 0
                opacity: live && !onConsole && !AppState.booting ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
            }

            // La séquence de démarrage n'est pas un écran mais une couche, posée
            // par-dessus toute l'application et retirée une fois jouée. Elle est
            // hors de la colonne pour garder sa taille pleine pendant que les
            // barres se déploient derrière elle.
            Loader {
                id: bootLayer
                anchors.fill: parent
                z: 5
                active: AppState.bootPlaying
                sourceComponent: BootScreen {
                    // La coque se révèle d'abord, le fondu de la séquence
                    // se joue par-dessus : les deux se croisent.
                    onHandoff: AppState.bootReveal()
                    onFinished: AppState.bootDone()
                    // La chaîne haute tension a refusé : on ne révèle rien, on
                    // remplace la séquence par le diagnostic.
                    onHvFault: AppState.openHvDiagnostic()
                }
            }

            // Diagnostic haute tension. Au-dessus de tout le reste, barre du haut
            // comprise : à cet instant il n'y a rien d'autre à faire que lire ce
            // qui ne va pas.
            Loader {
                anchors.fill: parent
                z: 6
                active: AppState.hvDiagnosticOpen
                sourceComponent: HvDiagnosticScreen {
                    onDismissed: AppState.dismissHvDiagnostic()
                }
            }

            // Sits above the screens purely as a depth cue — never interactive.
            Vignette {
                anchors.fill: parent
                z: 10
                strength: 0.40
            }
        }
    }
}
